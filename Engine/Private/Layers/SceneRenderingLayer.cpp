#include "Layers/SceneRenderingLayer.h"

#include "Assets/AssetManager.h"
#include "Assets/StaticMesh.h"
#include "CommonMacros.h"
#include "Core/CoreTimer.h"
#include "Core/DataStructures/Handle.h"
#include "Core/Engine.h"
#include "Core/Math/MathTypes.h"
#include "Core/Name.h"
#include "Graphics/Enums.h"
#include "Graphics/FrameGraph/RenderGraph.h"
#include "Graphics/FrameGraph/RenderGraphHelpers.h"
#include "Graphics/FrameGraph/RenderGraphUtils.h"
#include "Graphics/GPUDevice.h"
#include "Graphics/GeometryBuffer.h"
#include "Graphics/PostProcess.h"
#include "Graphics/ResourceBuilders.h"
#include "Graphics/Resources.h"
#include "Graphics/Shaders/SceneCullingCS.h"
#include "Graphics/Shaders/ToneMapperPostProcess.h"
#include "ProfilingMacros.h"
#include "World/Camera.h"
#include "World/MeshComponent.h"
#include "World/SceneGraph.h"
#include "World/ShadingComponents.h"
#include "World/World.h"

namespace Turbo
{
	struct FIndirectDrawBufferHeader
	{
		u32 mNumDrawCalls = 0;
		u32 __PADDING[3];
	};

	struct FDrawCall
	{
		glm::float4x4 mWorldTransform = glm::float4x4(1.f);

		THandle<FMesh> mMesh = {};
		THandle<FMaterial> mMaterial = {};
		THandle<FMaterial::Instance> mMaterialInstance = {};

		u64 mDrawCallHash = std::numeric_limits<u64>::max();

		glm::float3 mBoundsMin = {};
		glm::float3 mBoundsMax = {};
	};

	void SceneRenderingLayer::Init(Engine* engine)
	{
		mFrustumCullingPipeline = SceneCullingCS::CreatePipeline(engine->mGPU);
		mToneMapperPipeline = ToneMapperPostProcess::CreatePipeline(engine->mGPU);
	}

	void SceneRenderingLayer::Shutdown(Engine* engine)
	{
		engine->mGPU->DestroyPipeline(mFrustumCullingPipeline);
		engine->mGPU->DestroyPipeline(mToneMapperPipeline);
	}

	void SceneRenderingLayer::UpdateViewData(Engine* engine, FViewData& viewData)
	{
		TRACE_ZONE_SCOPED()

		auto mainCameraView = engine->mWorld->mRegistry.view<FCameraCache const, FWorldTransform const, FMainViewport const>();
		TURBO_CHECK(mainCameraView.begin() != mainCameraView.end())

		const entt::entity mainCameraEntity = *mainCameraView.begin();
		const FCameraCache& cameraCache = mainCameraView.get<FCameraCache>(mainCameraEntity);
		const FWorldTransform& cameraTransform = mainCameraView.get<FWorldTransform>(mainCameraEntity);

		viewData.mProjectionMatrix = cameraCache.mProjectionMatrix;
		viewData.mViewMatrix = glm::inverse(cameraTransform.mTransform);
		viewData.mWorldToProjection = viewData.mProjectionMatrix * viewData.mViewMatrix;
		viewData.mCameraPosition = TransformUtils::GetPosition(cameraTransform);

		CoreTimer* coreTimer = engine->mCoreTimer;

		viewData.mTime = coreTimer->mTimeFromEngineStart;
		viewData.mWorldTime = coreTimer->mTimeFromEngineStart;
		viewData.mDeltaTime = coreTimer->mDeltaTime;

		viewData.mViewFrustum = cameraCache.mViewFrustum;

		auto ppSettingsView = engine->mWorld->mRegistry.view<FPostProcessSettings>();
		if (ppSettingsView->empty() == false)
		{
         const FPostProcessSettings& exposureSettings =
            ppSettingsView.get<FPostProcessSettings>(*ppSettingsView.begin());

         viewData.mOneOverPreExposure = std::exp2(exposureSettings.mEV100);
   		viewData.mPreExposure = 1.f / viewData.mOneOverPreExposure;
		}
	}

	void SceneRenderingLayer::CreateIndirectRenderBuffers(Engine* engine, SceneView* sceneView, std::vector<DrawIndirectBucket>& outBuckets)
	{
		TRACE_ZONE_SCOPED()
		entt::registry& registry = engine->mWorld->mRegistry;

		entt::storage<FDrawCall> drawCalls;
		using FDrawCallIt = entt::storage<FDrawCall>::iterator;

		struct FMaterialBucket
		{
			THandle<FMaterial> mTargetMaterial = {};
			FDrawCallIt mStartIt = {};
			FDrawCallIt mEndIt = {};
		};

		std::vector<FMaterialBucket> materialBuckets;

		{
			TRACE_ZONE_SCOPED_N("Prepare drawcalls")

			const auto meshView = registry.view<FMeshComponent>();

			{
				TRACE_ZONE_SCOPED_N("Reserve storage")
				drawCalls.reserve(meshView.storage()->size());

				for (entt::entity entity : meshView)
				{
					drawCalls.emplace(entity);
				}
			}

			{
				TRACE_ZONE_SCOPED_N("Calculate transforms")

				const auto meshTransformView = registry.view<FMeshComponent, FWorldTransform>();
				for (entt::entity entity : meshTransformView)
				{
					FWorldTransform& worldTransformComp = meshTransformView.get<FWorldTransform>(entity);
					drawCalls.get(entity).mWorldTransform = worldTransformComp.mTransform;
				}

				const auto meshRelationView = registry.view<FMeshComponent, FRelationship>(entt::exclude<FWorldTransform>);
				for (entt::entity entity : meshRelationView)
				{
					const FRelationship& relationship = meshRelationView.get<FRelationship>(entity);
					drawCalls.get(entity).mWorldTransform = registry.get<FWorldTransform>(relationship.mParent).mTransform;
				}
			}

			{
				TRACE_ZONE_SCOPED_N("Fill draw calls")
				for (entt::entity entity : meshView)
				{
					const FMeshComponent& meshComponent = meshView.get<FMeshComponent>(entity);

					FDrawCall& currentDrawCall = drawCalls.get(entity);
					currentDrawCall.mMesh = meshComponent.mMesh;
					currentDrawCall.mMaterial = meshComponent.mMaterial;
					currentDrawCall.mMaterialInstance = meshComponent.mMaterialInstance;

					constexpr u64 kMaterialMask = 0xFFFF000000000000;
					constexpr u64 kMaterialInstanceMask = 0x0000FFFF00000000;
					constexpr u64 kMeshMask = 0x00000000FFFF0000;

					TURBO_CHECK(currentDrawCall.mMaterial.GetIndex() < 1 << std::popcount(kMaterialMask))
					TURBO_CHECK(currentDrawCall.mMaterial.GetIndex() < 1 << std::popcount(kMaterialInstanceMask))
					TURBO_CHECK(currentDrawCall.mMaterial.GetIndex() < 1 << std::popcount(kMeshMask))

					currentDrawCall.mDrawCallHash =
						static_cast<u64>(currentDrawCall.mMaterial.GetIndex()) << std::countr_zero(kMaterialMask)
						| static_cast<u64>(currentDrawCall.mMaterialInstance.GetIndex()) << std::countr_zero(kMaterialInstanceMask)
						| static_cast<u64>(currentDrawCall.mMesh.GetIndex()) << std::countr_zero(kMeshMask);
				}
			}
		}

		{
			TRACE_ZONE_SCOPED_N("Sort draw calls")
			drawCalls.sort([&](entt::entity left, const entt::entity& right)
			{
				return drawCalls.get(left).mDrawCallHash < drawCalls.get(right).mDrawCallHash;
			});
		}

		{
			materialBuckets.emplace_back();
			FMaterialBucket& currentBucket = materialBuckets.front();
			currentBucket.mTargetMaterial = drawCalls.begin()->mMaterial;
			currentBucket.mStartIt = drawCalls.begin();

			TRACE_ZONE_SCOPED_N("Create material buckets")
			for (FDrawCallIt drawCallIt = drawCalls.begin(); drawCallIt != drawCalls.end(); ++drawCallIt)
			{
				if (drawCallIt->mMaterial != currentBucket.mTargetMaterial)
				{
					currentBucket.mEndIt = drawCallIt;

					materialBuckets.emplace_back();
					currentBucket = materialBuckets.front();
					currentBucket.mTargetMaterial = drawCallIt->mMaterial;
					currentBucket.mStartIt = drawCallIt;
				}
			}

			currentBucket.mEndIt = drawCalls.end();
		}

		{
			TRACE_ZONE_SCOPED_N("Initialize render buckets' buffers")
			const FMaterialManager& materialManager = entt::locator<FMaterialManager>::value();
			const FAssetManager& assetManager = entt::locator<FAssetManager>::value();

			u32 numBuckets = materialBuckets.size();
			outBuckets.reserve(numBuckets);

			RenderGraph* renderGraph = engine->mRenderGraph;

			for (const FMaterialBucket& bucket : materialBuckets)
			{
				DrawIndirectBucket& drawIndirectBucket = outBuckets.emplace_back();
				drawIndirectBucket.mMaterialHandle = bucket.mTargetMaterial;

				const FMaterial* material = materialManager.AccessMaterial(bucket.mTargetMaterial);
				const u32 numDraws = bucket.mEndIt - bucket.mStartIt;
				drawIndirectBucket.mCount = numDraws;

				// Initialize buffers
				const FRGBufferInfo drawDataBufferInfo = {
					.mSize = numDraws * sizeof(FMaterial::IndirectDrawData),
					.mBufferFlags = EBufferFlags::CreateMapped | EBufferFlags::StorageBuffer,
					.mName = FName(fmt::format("{}_DrawData", material->mName))
				};
				drawIndirectBucket.mDrawBuffer = renderGraph->CreateBuffer(drawDataBufferInfo);

				const DeviceSize indirectCommandsBufferSize = sizeof(FIndirectDrawBufferHeader) + numDraws * sizeof(VkDrawIndirectCommand);
				const FRGBufferInfo indirectCommandsBufferInfo = {
					.mSize = indirectCommandsBufferSize,
					.mBufferFlags = EBufferFlags::CreateMapped | EBufferFlags::StorageBuffer | EBufferFlags::IndirectBuffer,
					.mName = FName(fmt::format("{}_IndirectCommands", material->mName))
				};
				drawIndirectBucket.mIndirectCommandBuffer = renderGraph->CreateBuffer(indirectCommandsBufferInfo);

				FMaterial::IndirectDrawData* drawDatum = renderGraph->AllocatePOD<FMaterial::IndirectDrawData>(numDraws);
				renderGraph->QueueBufferUpload({
					.mTargetBuffer = drawIndirectBucket.mDrawBuffer,
					.mData = drawDatum,
					.mDataSize = numDraws * sizeof(FMaterial::IndirectDrawData),
				});

				const FViewData* viewData = sceneView->mViewData;

				// Fill buffers
				u32 drawIndex = 0;
				for (FDrawCallIt drawCallIt = bucket.mStartIt; drawCallIt != bucket.mEndIt; ++drawCallIt)
				{
					FMaterial::IndirectDrawData& drawData = drawDatum[drawIndex];
					drawData.mModelToProj = viewData->mWorldToProjection * drawCallIt->mWorldTransform;
					drawData.mModelToView = viewData->mViewMatrix * drawCallIt->mWorldTransform;
					drawData.mModelToWorld = drawCallIt->mWorldTransform;
					drawData.mNormalModelToWorld = glm::float3x3(glm::transpose(glm::inverse(drawData.mModelToWorld)));

					drawData.mMaterialInstance = materialManager.GetMaterialInstanceAddress(drawCallIt->mMaterialInstance);
					drawData.mMaterialData = materialManager.GetMaterialDataAddress(bucket.mTargetMaterial);
					drawData.mMeshData = assetManager.GetMeshPointersAddress(drawCallIt->mMesh);

					drawIndex++;
				}
			}
		}
	}

	void SceneRenderingLayer::CreateSceneTLAS(Engine* engine, SceneView* sceneView)
	{
      TRACE_ZONE_SCOPED()

		std::vector<VkAccelerationStructureInstanceKHR> instances;
		auto& registry = engine->mWorld->mRegistry;

		GPUDevice* gpu = engine->mGPU;
		RenderGraph* renderGraph = engine->mRenderGraph;

		const auto meshView = registry.view<FMeshComponent>();
		instances.reserve(meshView.size());

		FAssetManager& assetManager = entt::locator<FAssetManager>::value();

		// Fill instances data
		for (entt::entity entity : meshView)
		{
			const FMeshComponent& meshComp = meshView.get<FMeshComponent>(entity);

			const glm::float4x4* transform = nullptr;
			if (const FWorldTransform* worldTransform = registry.try_get<FWorldTransform>(entity))
			{
            transform = &worldTransform->mTransform;
			}
			else if (const FRelationship* relationship = registry.try_get<FRelationship>(entity))
			{
            transform = &registry.get<FWorldTransform>(relationship->mParent).mTransform;
			}

			TURBO_CHECK(transform != nullptr)

			const FMesh* mesh = assetManager.AccessMesh(meshComp.mMesh);
			const AccelerationStructure* blas = gpu->AccessBLAS(mesh->mBlas);

			VkAccelerationStructureInstanceKHR& instance = instances.emplace_back();
			std::memcpy(instance.transform.matrix, glm::value_ptr(glm::transpose(*transform)), sizeof(VkTransformMatrixKHR));
			instance.mask = 0xFF; // all for now
			instance.instanceCustomIndex = meshComp.mMesh.GetIndex();
			instance.accelerationStructureReference = blas->mDeviceAddress;
		}

		const static FName tlasName{"SceneTLAS"};
		TLASBuilder tlasBuilder = {
			.mNumInstances = static_cast<u32>(instances.size()),
			.mName = tlasName
		};
		const AccelerationStructureSizeInfo& tlasSizeInfo = gpu->CalculateTLASSize(tlasBuilder);
		sceneView->mTLAS = gpu->CreateTLAS(tlasBuilder);
		const TLAS* sceneTLAS = gpu->AccessTLAS(sceneView->mTLAS);

		// As we regenerate TLAS each frame, we can enqueue it's deletion when the frame woudl be completed.
		gpu->DestroyTLAS(sceneView->mTLAS);

		// Create instances data buffer and queue for upload
		const static FName instancesBufferName("SceneTLASInstanceData");
		FRGResourceHandle instanceDataBufferHandle;
		void* instanceDataPtr;
      std::tie(instanceDataBufferHandle, instanceDataPtr) = renderGraph->CreateAndQueueBufferUpload(FCreateAndUploadBuffer{
         .mData = instances.data(),
         .mSize = instances.size() * sizeof(VkAccelerationStructureInstanceKHR),
         .mBufferFlags = EBufferFlags::AccelerationStructureInput,
         .mName = instancesBufferName,
		});

		// Create TLAS's scratch buffer
		const static FName scratchBufferName("SceneTLASScratch");
		const FRGResourceHandle scratchBufferHandle = renderGraph->CreateBuffer(FRGBufferInfo{
			.mSize = tlasSizeInfo.mBuildScratchSize,
			.mBufferFlags = EBufferFlags::AccelerationStructureStorage | EBufferFlags::AccelerationStructureInput
               		  | EBufferFlags::TransferSrc | EBufferFlags::StorageBuffer,
			.mName = scratchBufferName
		});

		sceneView->mTLASStorageBufferHandle = renderGraph->RegisterExternalBuffer(sceneTLAS->mBuffer);

		const FName passName("Build TLAS");
		FRGPassInitializer pass = renderGraph->AddPass(passName, EPassType::Compute);
		pass->ReadBuffer(instanceDataBufferHandle);
		pass->WriteBuffer(scratchBufferHandle);
		pass->WriteBuffer(sceneView->mTLASStorageBufferHandle);

		pass->mExecutePass.BindLambda(
			[=](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
			{
				const THandle<Buffer> instanceDataBuffer = resources.GetBuffer(instanceDataBufferHandle);
				const THandle<Buffer> scratchBuffer = resources.GetBuffer(scratchBufferHandle);

				cmd.BuildTLAS({
					.mTLAS = sceneView->mTLAS,
					.mInstanceDataBuffer = instanceDataBuffer,
					.mScratchBuffer = scratchBuffer,
				});
			}
		);
	}

	void SceneRenderingLayer::Render(Engine* engine)
	{
		TRACE_ZONE_SCOPED_N("SceneRenderingLayer: Render")

		World* world = engine->mWorld;

		SceneGraph::UpdateWorldTransforms(world->mRegistry);
		FCameraUtils::UpdateDirtyCameras(world->mRegistry);
		FCameraUtils::UpdateCameraFrustum(world->mRegistry);
		SceneGraph::ClearDirtyFlags(world->mRegistry);

		auto mainCameraView = world->mRegistry.view<FCamera>();
		if (mainCameraView.begin() == mainCameraView.end())
		{
			TURBO_LOG(LogSceneRendering, Error, "Scene doesn't contain any camera.")
			return;
		}

		SceneView* sceneView = engine->mRenderGraph->AllocatePOD<SceneView>();

		RenderScene(engine, sceneView);
		RenderPostProcess(engine, sceneView);
	}

	void SceneRenderingLayer::RenderScene(Engine* engine, SceneView* sceneView)
	{
		TRACE_ZONE_SCOPED_N("Render Scene")

		// Create and upload view data
		sceneView->mViewData = engine->mRenderGraph->AllocatePOD<FViewData>();
		sceneView->mViewDataBufferHandle = engine->mRenderGraph->CreateBuffer({
			.mSize = sizeof(FViewData),
			.mBufferFlags = EBufferFlags::CreateMapped | EBufferFlags::UniformBuffer,
			.mName = FName("ViewDataBuffer")
		});

		UpdateViewData(engine, *sceneView->mViewData);
		engine->mRenderGraph->QueueBufferUpload({
			.mTargetBuffer = sceneView->mViewDataBufferHandle,
			.mData = sceneView->mViewData,
			.mDataSize = sizeof(FViewData),
		});

		CreateSceneTLAS(engine, sceneView);

		// Create Lights buffers
		std::vector<FLight> lights;
		auto lightView = engine->mWorld->mRegistry.view<FLightComponent, FWorldTransform>();
		for (const entt::entity entity : lightView)
		{
			const FWorldTransform& transform = lightView.get<FWorldTransform>(entity);
			const FLightComponent& light = lightView.get<FLightComponent>(entity);

			if (light.mIntensity > TURBO_SMALL_NUMBER)
			{
				lights.emplace_back(
					light.mColor,
					light.mIntensity,
					TransformUtils::GetPosition(transform),
					light.mRange,
					TransformUtils::GetForward(transform),
					ForwardLightning::EncodeLightAnglesAndType(light.mInnerAngle, light.mOuterAngle, light.mType)
				);
			}
		}

		RenderGraph* renderGraph = engine->mRenderGraph;
		if (lights.empty() == false)
		{
			std::tie(sceneView->mLightsBufferHandle, sceneView->mLights) =
				renderGraph->CreateAndQueueBufferUpload<FLight>(FCreateAndUploadBuffer{
					.mData = lights.data(),
					.mSize = lights.size() * sizeof(FLight),
					.mBufferFlags = EBufferFlags::UniformBuffer,
					.mName = FName("PointLightBuffer")
				});
		}
		else
		{
			// This is a completely invalid solution. Let's do it!
			// TODO: Create dummy buffer in FEngineResources
			FLight dummyLight;

			std::tie(sceneView->mLightsBufferHandle, sceneView->mLights) =
				renderGraph->CreateAndQueueBufferUpload<FLight>(FCreateAndUploadBuffer{
					.mData = &dummyLight,
					.mSize = sizeof(FLight),
					.mBufferFlags = EBufferFlags::UniformBuffer,
					.mName = FName("PointLightBuffer")
				});
		}

		FWorldSettings worldSettings = {};
		auto worldSettingsView = engine->mWorld->mRegistry.view<FWorldSettings>();
		if (worldSettingsView->empty() == false)
		{
         worldSettings = worldSettingsView.get<FWorldSettings>(*worldSettingsView.begin());
		}

		// Create and upload scene data
		SceneData* sceneData = renderGraph->AllocatePOD<SceneData>();
		sceneData->mNumLights = lights.size();
		sceneData->mSceneTLAS = sceneView->mTLAS.GetIndex();
		sceneData->mAmbientLight = worldSettings.mAmbientLight;

		std::tie(sceneView->mSceneDataBufferHandle, sceneView->mSceneData) =
			renderGraph->CreateAndQueueBufferUpload<SceneData>(FCreateAndUploadBuffer{
				.mData = sceneData,
				.mSize = sizeof(SceneData),
				.mBufferFlags = EBufferFlags::UniformBuffer,
				.mName = FName("SceneDataBuffer")
			});

		std::vector<DrawIndirectBucket> drawIndirectBuckets;
		CreateIndirectRenderBuffers(engine, sceneView, drawIndirectBuckets);

		// Fill IndirectCommandsBuffer header
		for (const DrawIndirectBucket& bucket : drawIndirectBuckets)
		{
			RenderGraphUtils::AddFillBufferPass(renderGraph, bucket.mIndirectCommandBuffer, 0, sizeof(FIndirectDrawBufferHeader), 0);
		}

		// Geometry culling
		static FName cullingPassName = FName("GeometryCullingPass");
		FRGPassInitializer cullingPass = renderGraph->AddPass(cullingPassName, EPassType::Compute);

		cullingPass->ReadBuffer(sceneView->mViewDataBufferHandle);
		for (const DrawIndirectBucket& bucket : drawIndirectBuckets)
		{
			cullingPass->ReadBuffer(bucket.mDrawBuffer);
			cullingPass->WriteBuffer(bucket.mIndirectCommandBuffer);
		}

		cullingPass->mExecutePass.BindLambda(
			[drawIndirectBuckets, pipeline = mFrustumCullingPipeline, sceneView](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
			{
				cmd.BindPipeline(pipeline);

				const FAssetManager& assetManager = entt::locator<FAssetManager>::value();
				const Buffer* viewDataBuffer = gpu->AccessBuffer(resources.GetBuffer(sceneView->mViewDataBufferHandle));

				SceneCullingCS::FPushConstants pushConstants = {
					.mViewData = viewDataBuffer->mDeviceAddress,
					.mBounds = assetManager.GetBoundsAddress()
				};

				for (const DrawIndirectBucket& bucket : drawIndirectBuckets)
				{
					const Buffer* drawBuffer = gpu->AccessBuffer(resources.GetBuffer(bucket.mDrawBuffer));
					const Buffer* indirectCommandBuffer = gpu->AccessBuffer(resources.GetBuffer(bucket.mIndirectCommandBuffer));

					pushConstants.mDrawData = drawBuffer->mDeviceAddress;
					pushConstants.mDrawIndirectCommand = indirectCommandBuffer->mDeviceAddress;
					pushConstants.mNumDraws = bucket.mCount;

					cmd.PushConstants(&pushConstants, sizeof(pushConstants));

					const glm::uint3 groupCount = glm::uint3(Math::DivideAndRoundUp<u32>(bucket.mCount, 64), 1, 1 );

					cmd.Dispatch(groupCount);
				}
			}
		);

		FGeometryBuffer& geometryBuffer = entt::locator<FGeometryBuffer>::value();

		// Depth pre-pass
		{
			const static FName depthPrepassName = FName("DepthPrepass");
			FRGPassInitializer depthPass = renderGraph->AddPass(depthPrepassName, EPassType::Graphics);

			depthPass->SetDepthStencilAttachment({
				.mTexture = geometryBuffer.mDepthStencil,
				.mLoadOp = ELoadOp::Clear,
				.mClearColor = EClearColor::Zero
			});

			depthPass->ReadBuffer(sceneView->mViewDataBufferHandle);

			for (const DrawIndirectBucket& bucket : drawIndirectBuckets)
			{
				depthPass->ReadBuffer(bucket.mIndirectCommandBuffer);
				depthPass->ReadBuffer(bucket.mDrawBuffer);
			}

			depthPass->mExecutePass.BindLambda(
				[=](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
				{
					FMaterialManager& materialManager = entt::locator<FMaterialManager>::value();

					for (const DrawIndirectBucket& bucket : drawIndirectBuckets)
					{
						TRACE_ZONE_SCOPED_N("Render Depth Pre-Pass")
						TRACE_GPU_SCOPED(gpu, cmd, "Render Depth Pre-Pass")

						const FMaterial* material = materialManager.AccessMaterial(bucket.mMaterialHandle);
						if (material->mDepthOnlyPipeline)
						{
							cmd.BindPipeline(material->mDepthOnlyPipeline);
							cmd.BindDescriptorSet(gpu->mBindlessResourcesSet, 0);

							const Buffer* drawBuffer = gpu->AccessBuffer(resources.GetBuffer(bucket.mDrawBuffer));
							const Buffer* viewDataBuffer = gpu->AccessBuffer(resources.GetBuffer(sceneView->mViewDataBufferHandle));

							const FMaterial::PushConstants pushConstants = {
								.mViewData = viewDataBuffer->mDeviceAddress,
								.mDrawData = drawBuffer->mDeviceAddress
							};

							const THandle<Buffer> commandBufferHandle = resources.GetBuffer(bucket.mIndirectCommandBuffer);

							cmd.PushConstants(&pushConstants, sizeof(pushConstants));
							cmd.DrawIndirectCount(DrawIndirectCountParams{
								.mBuffer = commandBufferHandle,
								.mOffset = sizeof(FIndirectDrawBufferHeader),
								.mCountBuffer = commandBufferHandle,
								.mCountOffset = offsetof(FIndirectDrawBufferHeader, mNumDrawCalls),
								.mMaxDrawCount = bucket.mCount,
								.mStride = sizeof(VkDrawIndirectCommand),
							});
						}
					}
				});
		}

		// Base Pass
		{
			const static FName geometryPassName = FName("GeometryPass");
			FRGPassInitializer geometryPass = renderGraph->AddPass(geometryPassName, EPassType::Graphics);

			geometryPass->AddAttachment(
				{
					.mTexture = geometryBuffer.mSceneColor,
					.mLoadOp = ELoadOp::Clear,
					.mClearColor = EClearColor::OpaqueBlack
				},
				0);
			geometryPass->SetDepthStencilAttachment({
				.mTexture = geometryBuffer.mDepthStencil,
				.mLoadOp = ELoadOp::Load,
				.mStoreOp = EStoreOp::DontCare
			});

			geometryPass->ReadBuffer(sceneView->mViewDataBufferHandle);
			geometryPass->ReadBuffer(sceneView->mSceneDataBufferHandle);
			geometryPass->ReadBuffer(sceneView->mLightsBufferHandle);

			for (const DrawIndirectBucket& bucket : drawIndirectBuckets)
			{
				geometryPass->ReadBuffer(bucket.mIndirectCommandBuffer);
				geometryPass->ReadBuffer(bucket.mDrawBuffer);
			}

			geometryPass->mExecutePass.BindLambda(
				[=](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
				{
					FMaterialManager& materialManager = entt::locator<FMaterialManager>::value();

					for (const DrawIndirectBucket& bucket : drawIndirectBuckets)
					{
						TRACE_ZONE_SCOPED_N("Render Bucket")
						TRACE_GPU_SCOPED(gpu, cmd, "Render Bucket")

						const FMaterial* material = materialManager.AccessMaterial(bucket.mMaterialHandle);
						cmd.BindPipeline(material->mGraphicsPipeline);
						cmd.BindDescriptorSet(gpu->mBindlessResourcesSet, 0);

						const Buffer* drawBuffer = gpu->AccessBuffer(resources.GetBuffer(bucket.mDrawBuffer));
						const Buffer* viewDataBuffer = gpu->AccessBuffer(resources.GetBuffer(sceneView->mViewDataBufferHandle));
						const Buffer* sceneDataBuffer = gpu->AccessBuffer(resources.GetBuffer(sceneView->mSceneDataBufferHandle));
						const Buffer* lightsBuffer = gpu->AccessBuffer(resources.GetBuffer(sceneView->mLightsBufferHandle));

						const FMaterial::PushConstants pushConstants = {
							.mViewData = viewDataBuffer->mDeviceAddress,
							.mSceneData = sceneDataBuffer->mDeviceAddress,
							.mLightData = lightsBuffer->mDeviceAddress,
							.mDrawData = drawBuffer->mDeviceAddress
						};

						THandle<Buffer> commandBufferHandle = resources.GetBuffer(bucket.mIndirectCommandBuffer);

						cmd.PushConstants(&pushConstants, sizeof(pushConstants));
						cmd.DrawIndirectCount(DrawIndirectCountParams{
							.mBuffer = commandBufferHandle,
							.mOffset = sizeof(FIndirectDrawBufferHeader),
							.mCountBuffer = commandBufferHandle,
							.mCountOffset = offsetof(FIndirectDrawBufferHeader, mNumDrawCalls),
							.mMaxDrawCount = bucket.mCount,
							.mStride = sizeof(VkDrawIndirectCommand),
						});
					}

					static const LiteralString kRenderBuckets = "Render Buckets";
					TRACE_PLOT_CONFIGURE(kRenderBuckets, EPlotFormat::Number, true, true, 0xFFFF00)
					TRACE_PLOT(kRenderBuckets, static_cast<i64>(drawIndirectBuckets.size()))
				}
			);

		}
	}

	void SceneRenderingLayer::RenderPostProcess(Engine* engine, SceneView* sceneView)
	{
		TRACE_ZONE_SCOPED_N("Render Post-Process")

		const FGeometryBuffer& geometryBuffer = entt::locator<FGeometryBuffer>::value();

		// Tone Mapping
		{
			FPostProcessSettings settings = {};

			if (const auto settingsView = engine->mWorld->mRegistry.view<FPostProcessSettings>();
				settingsView.begin() != settingsView.end())
			{
				settings = settingsView.get<FPostProcessSettings>(*settingsView.begin());
			}

			RenderGraph* renderGraph = engine->mRenderGraph;

			ToneMapperPostProcess::FUniformBuffer* uniformBufferData = renderGraph->AllocatePOD<ToneMapperPostProcess::FUniformBuffer>();
			uniformBufferData->mOneOverPreExposure = glm::exp2(settings.mEV100);
			uniformBufferData->mExposure = 1.f / uniformBufferData->mOneOverPreExposure;
			uniformBufferData->mSaturation = settings.mAgXSaturation;
			uniformBufferData->mOffset = settings.mAgXOffset;
			uniformBufferData->mSlope = settings.mAgXSlope;
			uniformBufferData->mPower = settings.mAgXPower;

			const static FName uniformBufferName = FName("ToneMapper.UniformBuffer");
			FRGResourceHandle uniformBufferHandle;
			std::tie(uniformBufferHandle, uniformBufferData) =
				renderGraph->CreateAndQueueBufferUpload<ToneMapperPostProcess::FUniformBuffer>(FCreateAndUploadBuffer{
					.mData = uniformBufferData,
					.mSize = sizeof(ToneMapperPostProcess::FUniformBuffer),
					.mBufferFlags = EBufferFlags::UniformBuffer,
					.mName = uniformBufferName
				});

			const static FName passName = FName("ToneMapping");
			FRGPassInitializer pass = renderGraph->AddPass(passName, EPassType::Compute);
			pass->ReadBuffer(uniformBufferHandle);
			pass->ReadTexture(geometryBuffer.mSceneColor);
			pass->WriteTexture(geometryBuffer.mAfterToneMap);

			pass->mExecutePass.BindLambda(
				[=, pipeline = mToneMapperPipeline](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
				{
   				const THandle<Texture> sceneColorHandle = resources.GetTexture(geometryBuffer.mSceneColor);
					const Texture* sceneColor = gpu->AccessTexture(sceneColorHandle);
					const THandle<Texture> afterToneMapHandle = resources.GetTexture(geometryBuffer.mAfterToneMap);
					const Buffer* uniformBuffer = gpu->AccessBuffer(resources.GetBuffer(uniformBufferHandle));
					const Buffer* viewDataBuffer = gpu->AccessBuffer(resources.GetBuffer(sceneView->mViewDataBufferHandle));

					const ToneMapperPostProcess::FPushConstants pushConstants = {
   					.mSceneColor = sceneColorHandle.GetIndex(),
   					.mOutput = afterToneMapHandle.GetIndex(),
						.mTextureSize = sceneColor->GetSize2D(),
						.mUniforms = uniformBuffer->mDeviceAddress,
					};

					cmd.BindPipeline(pipeline);
					cmd.PushConstants(&pushConstants, sizeof(pushConstants));
					cmd.BindDescriptorSet(gpu->mBindlessResourcesSet, 0);
					cmd.BindDescriptorSet(resources.mDescriptorSet, 1);

					const glm::uint3 groupCount = Math::DivideAndRoundUp<glm::uint3>(
						sceneColor->GetSize3D(),
						glm::uint3(8, 8, 1)
					);
					cmd.Dispatch(groupCount);
				});
		}
	}

} // Turbo
