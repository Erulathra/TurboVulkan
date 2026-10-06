#include "Graphics/GPUDevice.h"

#include "Assets/EngineResources.h"
#include "CommonMacros.h"
#include "Core/DataStructures/Handle.h"
#include "Core/Engine.h"
#include "Core/Utils/Algo.h"
#include "Core/Utils/StringUtils.h"
#include "Core/Window.h"
#include "Graphics/CommandBuffer.h"
#include "Graphics/GeometryBuffer.h"
#include "Graphics/GraphicsCore.h"
#include "Graphics/ResourceBuilders.h"
#include "Graphics/Resources.h"
#include "Graphics/ShaderCompiler.h"
#include "Graphics/ShaderCompiler.h"
#include "Graphics/VulkanInitializers.h"
#include "ProfilingMacros.h"
#include "ProfilingMacros.h"
#include "TurboLog.h"
#include "VkBootstrap.h"

namespace Turbo
{
	void GPUDevice::Init(Engine* engine)
	{
		TURBO_LOG(LogGPUDevice, Info, "Initializing GPU Device.");

		// TODO(SS): Replace with ZII
		new (this) GPUDevice();

		/* Init vk instance */
		u32 windowExtensionsCount;
		char const* const* instanceRequiredExtensions = engine->mWindow->GetVulkanRequiredExtensions(windowExtensionsCount);

		volkInitialize();

		vkb::InstanceBuilder instanceBuilder;
		instanceBuilder
			.enable_extensions(windowExtensionsCount, instanceRequiredExtensions)
#if WITH_DEBUG_RENDERING_FEATURES
			.enable_extension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME)
#endif // WITH_DEBUG_RENDERING_FEATURES
#if WITH_VALIDATION_LAYERS
			.request_validation_layers(true)
			.set_debug_callback(&GPUDevice::ValidationLayerCallback)
#endif // WITH_VALIDATION_LAYERS
			.require_api_version(kVulkanVersion);

		vkb::Result<vkb::Instance> buildInstanceResult = instanceBuilder.build();
		TURBO_CHECK_MSG(buildInstanceResult, "Vulkan Instance Creation failed. Reason: {}", buildInstanceResult.error().message())

		mVkInstance = buildInstanceResult.value();
		mVkDebugUtilsMessenger = buildInstanceResult.value().debug_messenger;
		volkLoadInstanceOnly(mVkInstance);

		/* Create Vulkan surface */
		TURBO_CHECK(engine->mWindow->CreateVulkanSurface(mVkInstance, mVkWindowSurface));

		/* Select physical device */
		VkPhysicalDeviceFeatures deviceFeatures = {
			.multiDrawIndirect = true,
			.textureCompressionBC = true,
			.shaderFloat64 = true,
			.shaderInt64 = true,
		};

		VkPhysicalDeviceVulkan11Features device11Features = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES,
			.shaderDrawParameters = true,
		};

		VkPhysicalDeviceVulkan12Features device12Features = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
			.drawIndirectCount = true,
			.storagePushConstant8 = true,
			.shaderInt8 = true,
			.descriptorIndexing = true,
			.descriptorBindingUniformBufferUpdateAfterBind = true,
			.descriptorBindingSampledImageUpdateAfterBind = true,
			.descriptorBindingStorageImageUpdateAfterBind = true,
			.descriptorBindingStorageBufferUpdateAfterBind = true,
			.descriptorBindingPartiallyBound = true,
			.runtimeDescriptorArray = true,
			.scalarBlockLayout = true,
			.bufferDeviceAddress = true,
		};

		VkPhysicalDeviceVulkan13Features device13Features = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES,
			.synchronization2 = true,
			.dynamicRendering = true,
		};

		VkPhysicalDeviceAccelerationStructureFeaturesKHR accelerationStructureFeatures = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR,
			.accelerationStructure = true,
			.descriptorBindingAccelerationStructureUpdateAfterBind = true,
		};

		VkPhysicalDeviceRayTracingPipelineFeaturesKHR rayTracingPipelineFeatures = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR,
			.rayTracingPipeline = true,
		};

		VkPhysicalDeviceRayQueryFeaturesKHR rayQueryFeatures = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR,
			.rayQuery = true,
		};

		vkb::PhysicalDeviceSelector physicalDeviceSelector(buildInstanceResult.value());
		physicalDeviceSelector
			.set_surface(mVkWindowSurface)
			.require_present(true)
			.set_required_features(deviceFeatures)
			.set_required_features_11(device11Features)
			.set_required_features_12(device12Features)
			.set_required_features_13(device13Features)
			.set_minimum_version(1, 3)
			.prefer_gpu_device_type(vkb::PreferredDeviceType::discrete)
			// Required to present image
			.add_required_extension(VK_KHR_SWAPCHAIN_EXTENSION_NAME)
			// Ray tracing required extensions
			.add_required_extension(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME)
			.add_required_extension(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)
			.add_required_extension_features(accelerationStructureFeatures)
			.add_required_extension(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME)
			.add_required_extension(VK_KHR_RAY_QUERY_EXTENSION_NAME)
			.add_required_extension_features(rayTracingPipelineFeatures)
			.add_required_extension_features(rayQueryFeatures);

		vkb::Result<vkb::PhysicalDevice> selectPhysicalDeviceResult = physicalDeviceSelector.select();
		TURBO_CHECK_MSG(selectPhysicalDeviceResult, "Physical device selection failed. Reason: {}", selectPhysicalDeviceResult.error().message())

		vkb::PhysicalDevice physicalDevice = selectPhysicalDeviceResult.value();
		mVkPhysicalDevice = selectPhysicalDeviceResult.value();
		TURBO_LOG(LogGPUDevice, Info, "Selected {} as primary physical device.", physicalDevice.name);

		/* Fetch selected physical device properties */
		mVkAccelerationStructureProperties = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR,
			.pNext = nullptr,
		};
		mVkRayTracingProperties = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR,
			.pNext = &mVkAccelerationStructureProperties,
		};
		mVkPhysicalDeviceProperties = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
			.pNext = &mVkRayTracingProperties,
		};
		vkGetPhysicalDeviceProperties2(mVkPhysicalDevice, &mVkPhysicalDeviceProperties);

		/* Create device */
		vkb::DeviceBuilder deviceBuilder(physicalDevice);
		vkb::Result<vkb::Device> buildDeviceResult = deviceBuilder.build();
		TURBO_CHECK_MSG(buildDeviceResult, "Device creation failed. Reason: {}", buildDeviceResult.error().message())

		mVkDevice = buildDeviceResult.value();
		volkLoadDevice(mVkDevice);

		vkb::Result<VkQueue> getQueueResult = buildDeviceResult->get_queue(vkb::QueueType::graphics);
		TURBO_CHECK_MSG(getQueueResult, "Queue query failed. Reason: {}", getQueueResult.error().message())
		mVkGraphicsQueue = getQueueResult.value();

		vkb::Result<u32> getQueueIndexResult = buildDeviceResult->get_queue_index(vkb::QueueType::graphics);
		TURBO_CHECK_MSG(getQueueIndexResult, "Queue family query failed. Reason: {}", getQueueIndexResult.error().message())
		mVkGraphicsQueueFamilyIndex = getQueueIndexResult.value();

		const u32 presentQueueFamily = buildDeviceResult->get_queue_index(vkb::QueueType::present).value();

		TURBO_CHECK_MSG(
			mVkGraphicsQueueFamilyIndex == presentQueueFamily,
			"Graphics queue family ({}) is different than present queue family ({}).",
			mVkGraphicsQueueFamilyIndex,
			presentQueueFamily
		)

		/* Init VMA */
		{
			VmaAllocatorCreateInfo createInfo = {
				.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT,
				.physicalDevice = mVkPhysicalDevice,
				.device = mVkDevice,
				.instance = mVkInstance,
				.vulkanApiVersion = VK_API_VERSION_1_3,
			};

			VmaVulkanFunctions vmaVulkanFunctions = {};
			vmaImportVulkanFunctionsFromVolk(&createInfo, &vmaVulkanFunctions);
			createInfo.pVulkanFunctions = &vmaVulkanFunctions;

			CHECK_VULKAN(vmaCreateAllocator(&createInfo, &mVmaAllocator));
		}

		/* Initialize immediate commands */
		{
			const VkFenceCreateInfo immediateCommandsFenceCreateInfo = VkInit::FenceCreateInfo(VK_FENCE_CREATE_SIGNALED_BIT);
			CHECK_VULKAN(vkCreateFence(mVkDevice, &immediateCommandsFenceCreateInfo, nullptr, &mImmediateCommandsFence))

			const VkCommandPoolCreateInfo commandPoolCreateInfo = VkInit::CommandPoolCreateInfo(
				mVkGraphicsQueueFamilyIndex,
				VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT
			);
			CHECK_VULKAN(vkCreateCommandPool(mVkDevice, &commandPoolCreateInfo, nullptr, &mImmediateCommandsPool))

			CreateCommandBuffer(mImmediateCommandsPool, FName("ImmediateGPUCommands"), &mImmediateCommandsBuffer);
		}

		EngineResources::InitEngineSamplers(this);
		EngineResources::InitEngineTextures(this);

		/* Initialize bindless resources */
		{
			TURBO_LOG(LogGPUDevice, Info, "Initializing bindless resources")
			const VkDescriptorPoolSize poolSizes[] = {
				{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kTexturePoolSize},
				{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kTexturePoolSize},
				{VK_DESCRIPTOR_TYPE_SAMPLER, kSamplerPoolSize},
				{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, kTLASDescriptors},
			};
			const VkDescriptorPoolCreateInfo poolCreateInfo = {
				.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
				.pNext = nullptr,
				.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
				.maxSets = 1,
				.poolSizeCount = ArrayLen(poolSizes),
				.pPoolSizes = poolSizes,
			};
			CHECK_VULKAN(vkCreateDescriptorPool(mVkDevice, &poolCreateInfo, nullptr, &mBindlessResources.mVkPool))
			SetResourceName(VK_OBJECT_TYPE_DESCRIPTOR_POOL, (u64)mBindlessResources.mVkPool, "BindlessResourcesPool");

			const VkDescriptorBindingFlags bindingFlags = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
			mBindlessResources.mLayout = CreateDescriptorSetLayout({
				.mBindings = {
					{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,              BindlessResourcesBindings::kSampledImage, kTexturePoolSize, bindingFlags, FName("texturePool")  },
					{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,              BindlessResourcesBindings::kStorageImage, kTexturePoolSize, bindingFlags, FName("rwTexturePool")},
					{VK_DESCRIPTOR_TYPE_SAMPLER,                    BindlessResourcesBindings::kSampler,		kSamplerPoolSize, bindingFlags, FName("samplerPool")  },
					{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, BindlessResourcesBindings::kTLAS,			kTLASDescriptors, bindingFlags, FName("tlasPool")	   },
				},
				.mFlags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,
				.mName = FName("BindlessResources")
			});
			TURBO_CHECK(mBindlessResources.mLayout)

			const DescriptorSetLayout* descriptorSetLayout = AccessDescriptorSetLayout(mBindlessResources.mLayout);
			const VkDescriptorSetAllocateInfo allocateInfo = {
				.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
				.pNext = nullptr,
				.descriptorPool = mBindlessResources.mVkPool,
				.descriptorSetCount = 1,
				.pSetLayouts = &descriptorSetLayout->mVkLayout,
			};
			CHECK_VULKAN(vkAllocateDescriptorSets(mVkDevice, &allocateInfo, &mBindlessResources.mVkSet))
			SetResourceName(VK_OBJECT_TYPE_DESCRIPTOR_SET, (u64)mBindlessResources.mVkSet, "BindlessResourcesSet");

			mBindlessResources.mTLASBindingSlots.Init(engine->mPlatformMemory->mPersistentData, kTLASDescriptors);
			mBindlessResources.mTLASBindingSlots.Set(0, true); // NOTE(SS): Set `null` index as used.
		}

		/* Create swapchain */
		CreateSwapchain(engine->mWindow->GetFrameBufferSize());

		/* Initialize frame datas */
		{
			TURBO_LOG(LogGPUDevice, Info, "Creating frames data")
			const VkFenceCreateInfo frameDataFenceCreateInfo = VkInit::FenceCreateInfo(VK_FENCE_CREATE_SIGNALED_BIT);
			const VkSemaphoreCreateInfo frameDataSemaphoreCreateInfo = VkInit::SemaphoreCreateInfo();

			for (u32 frameDataId = 0; frameDataId < kMaxFramesInFlight; ++frameDataId)
			{
				FrameInFlight& frameData = mFramesInFlightData[frameDataId];

				CHECK_VULKAN(vkCreateFence(mVkDevice, &frameDataFenceCreateInfo, nullptr, &frameData.mCommandBufferFence))
				CHECK_VULKAN(vkCreateSemaphore(mVkDevice, &frameDataSemaphoreCreateInfo, nullptr, &frameData.mImageSemaphore))

				const VkCommandPoolCreateInfo commandPoolCreateInfo = VkInit::CommandPoolCreateInfo(mVkGraphicsQueueFamilyIndex);
				CHECK_VULKAN(vkCreateCommandPool(mVkDevice, &commandPoolCreateInfo, nullptr, &frameData.mVkCommandPool))

				static FName CommandBufferName = FName("MainCommandBuffer");
				CreateCommandBuffer(frameData.mVkCommandPool, CommandBufferName, &frameData.mCmd);
			}
		}

		/* Initialize shader compiler */
		{
			// Move to platform layer
			mShaderComplier = (ShaderCompiler*)engine->mPlatformMemory->mPersistentData.Allocate(sizeof(ShaderCompiler));
			mShaderComplier->Init(engine);
		}

/* Initialize GPU profiler */
#if WITH_PROFILER
		CHECK_VULKAN(vkResetCommandPool(mVkDevice, mImmediateCommandsPool, 0));
		mTraceGpuCtx = TRACE_CREATE_GPU_CTX(
			mVkInstance,
			mVkPhysicalDevice,
			mVkDevice,
			mVkGraphicsQueue,
			mImmediateCommandsBuffer.mVkCommandBuffer,
			vkGetInstanceProcAddr,
			vkGetDeviceProcAddr
		);
#endif // WITH_PROFILER

		{
			/* Initialize render-graph resources */
			const VkDescriptorPoolSize poolSizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2 * kMaxFramesInFlight}};
			const VkDescriptorPoolCreateInfo poolCreateInfo = {
				.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
				.maxSets = kMaxFramesInFlight,
				.poolSizeCount = 1,
				.pPoolSizes = poolSizes,
			};

			CHECK_VULKAN(vkCreateDescriptorPool(mVkDevice, &poolCreateInfo, nullptr, &mRenderGraphResources.mVkPool));
			SetResourceName(VK_OBJECT_TYPE_DESCRIPTOR_POOL, (u64)mRenderGraphResources.mVkPool, "RenderGraphPool");

			mRenderGraphResources.mLayout = CreateDescriptorSetLayout({
				.mBindings = {
					{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 0, 1, 0, FName("rgTextureBindingTable")},
					{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, 1, 0, FName("rgBufferBindingTable")},
				},
				.mName = FName("RenderGraphUniforms"),
			});
			TURBO_CHECK(mRenderGraphResources.mLayout)

			const DescriptorSetLayout* setLayout = AccessDescriptorSetLayout(mRenderGraphResources.mLayout);
			TURBO_CHECK(setLayout);

  			const VkDescriptorSetAllocateInfo allocateInfo = {
  				.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
  				.descriptorPool = mRenderGraphResources.mVkPool,
  				.descriptorSetCount = 1,
  				.pSetLayouts = &setLayout->mVkLayout,
  			};

			for (u32 i = 0; i < kMaxFramesInFlight; ++i)
			{
				/* Create descriptor set per frame in flight */
				VkDescriptorSet& vkSet = mRenderGraphResources.mSets[i];
				CHECK_VULKAN(vkAllocateDescriptorSets(mVkDevice, &allocateInfo, &vkSet))

				char name[32];
				StringUtils::SPrintf(MakeStringView(name), "RenderGraph_%i", i);
				SetResourceName(VK_OBJECT_TYPE_DESCRIPTOR_SET, (u64)vkSet, name);
			}
		}
	}

	void GPUDevice::RecreatePipelines()
	{
		WaitIdle();

		TURBO_LOG(LogGPUDevice, Info, "Recompiling pipelines")

		mPipelinePool.ForEachEntry(
			[&](THandle<Pipeline> pipelineHandle)
			{
				Pipeline* pipeline = mPipelinePool.Get(pipelineHandle);

				ShaderState& shaderState = mShaderStates[pipeline->mHandle.GetIndex()];
				for (VkShaderModule shaderModule : shaderState.mModules)
				{
					GetDestroyQueue()->mShaderStagesToDestroy.Push(shaderModule);
				}

				vkDestroyPipelineLayout(mVkDevice, pipeline->mVkLayout, nullptr);
				vkDestroyPipeline(mVkDevice, pipeline->mVkPipeline, nullptr);

				CreatePipeline(mCachedPipelineBuilders[pipelineHandle.GetIndex()], pipelineHandle);
			});
	}

	void GPUDevice::HandleEvent(FEventBase& event)
	{
		// TODO(SS): Handle window resize event
	}

	THandle<Buffer> GPUDevice::CreateBuffer(const BufferBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		const THandle<Buffer> handle = mBufferPool.Acquire();
		TURBO_CHECK(handle)

		#if WITH_ASSERTIONS
		if ((builder.mBufferFlags & EBufferFlags::UniformBuffer) == EBufferFlags::UniformBuffer)
		{
			TURBO_CHECK(builder.mSize < kMaxUniformBufferSize);
		}
		#endif // WITH_ASSERTIONS

		Buffer* buffer = AccessBuffer(handle);
		buffer->mDeviceSize = builder.mSize;

		buffer->mName = builder.mName;
		buffer->mBufferFlags = builder.mBufferFlags;

		VkBufferCreateInfo createInfo = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.pNext = nullptr,
		};

		createInfo.size = buffer->mDeviceSize;
		createInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::UniformBuffer) != 0 ? VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::StorageBuffer) != 0 ? VK_BUFFER_USAGE_STORAGE_BUFFER_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::IndexBuffer) != 0 ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::TransferSrc) != 0 ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::IndirectBuffer) != 0 ? VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::AccelerationStructureStorage) != 0 ? VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::AccelerationStructureInput) != 0 ? VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR : 0;

		VmaAllocationCreateInfo allocationCreateInfo = {
			.usage = VMA_MEMORY_USAGE_AUTO
		};

		allocationCreateInfo.flags |= (builder.mBufferFlags & EBufferFlags::CreateMapped) != 0
		  	? (VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT) : 0;

		// Align AS buffer to required alignment
		DeviceSize minAlignment = 0;
		if ((builder.mBufferFlags & EBufferFlags::AccelerationStructureStorage) != 0)
		{
			minAlignment = mVkAccelerationStructureProperties.minAccelerationStructureScratchOffsetAlignment;
		}

		VmaAllocationInfo allocationInfo = {};
		CHECK_VULKAN(vmaCreateBufferWithAlignment(
			mVmaAllocator,
			&createInfo,
			&allocationCreateInfo,
			minAlignment,
			&buffer->mVkBuffer,
			&buffer->mAllocation,
			&allocationInfo
		))
		SetResourceName(VK_OBJECT_TYPE_BUFFER, (u64)buffer->mVkBuffer, builder.mName.ToCString());

		buffer->mMappedAddress = static_cast<ByteType*>(allocationInfo.pMappedData);

		const VkBufferDeviceAddressInfo deviceAddressInfo = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
			.pNext = nullptr,
			.buffer = buffer->mVkBuffer,
		};
		buffer->mDeviceAddress = vkGetBufferDeviceAddress(mVkDevice, &deviceAddressInfo);
		TURBO_CHECK(buffer->mDeviceAddress != 0)

		if (builder.mInitialData)
		{
			VkMemoryPropertyFlags memoryProperties;
			vmaGetAllocationMemoryProperties(mVmaAllocator, buffer->mAllocation, &memoryProperties);

			if (memoryProperties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
			{
				TRACE_ZONE_SCOPED_N("Copy mapped")
				CHECK_VULKAN(vmaCopyMemoryToAllocation(mVmaAllocator, builder.mInitialData, buffer->mAllocation, 0, builder.mSize));
			}
			else // Use staging buffer
			{
				TRACE_ZONE_SCOPED_N("Copy staging buffer")

				ImmediateSubmit([&](CommandBuffer* cmd)
				{
					const BufferBuilder stagingBufferBuilder = BufferBuilder::CreateStagingBuffer(builder.mInitialData, builder.mSize);
					const THandle<Buffer> stagingBuffer = CreateBuffer(stagingBufferBuilder);

					cmd->CopyBuffer(stagingBuffer, handle, builder.mSize);
					DestroyBuffer(stagingBuffer);
				});
			}
		}

		return handle;
	}

	THandle<Texture> GPUDevice::CreateTexture(const TextureBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		using namespace TextureFormat;

		const THandle<Texture> handle = mTexturePool.Acquire();
		TURBO_CHECK(handle)

		Texture* texture = AccessTexture(handle);
		*texture = {
			.mFlags = builder.mFlags,
			.mFormat = builder.mFormat,
			.mWidth = builder.mWidth,
			.mHeight = builder.mHeight,
			.mDepth = builder.mDepth,
			.mNumMips = builder.mNumMips,

			.mHandle = handle,
			.mName = builder.mName
		};

		/* Create Image */
		VkImageCreateInfo imageCreateInfo = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
			.pNext = nullptr,

			.imageType = ToVkImageType(builder.mType),
			.format = builder.mFormat,
			.extent = {
				.width  = builder.mWidth,
				.height = builder.mHeight,
				.depth  = builder.mDepth
			},
			.mipLevels = builder.mNumMips,

			// Hardcoded
			.arrayLayers = 1,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.tiling = VK_IMAGE_TILING_OPTIMAL,
		};

		const bool bStorageImage = (builder.mFlags & ETextureFlags::StorageImage) != 0;

		imageCreateInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		imageCreateInfo.usage |= (builder.mFlags & ETextureFlags::SampledImage) != 0 ? VK_IMAGE_USAGE_SAMPLED_BIT : 0;
		imageCreateInfo.usage |= (builder.mFlags & ETextureFlags::StorageImage) != 0 ? VK_IMAGE_USAGE_STORAGE_BIT: 0;

		if ((builder.mFlags & ETextureFlags::RenderTarget) != 0)
		{
			imageCreateInfo.usage |= HasDepthOrStencil(builder.mFormat)
					? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
					: VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		}

		imageCreateInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		imageCreateInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		VmaAllocationCreateInfo allocationCreateInfo = {
			.usage = VMA_MEMORY_USAGE_AUTO,
		};

		VmaAllocationInfo allocationInfo = {};
		CHECK_VULKAN(vmaCreateImage(
			mVmaAllocator,
			&imageCreateInfo,
			&allocationCreateInfo,
			&texture->mVkImage,
			&texture->mAllocation,
			&allocationInfo
		));

		/* Create Image View */
		VkImageViewCreateInfo viewCreateInfo = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
			.pNext = nullptr,
			.image = texture->mVkImage,
			.viewType = ToVkImageViewType(builder.mType),
			.format = builder.mFormat,
			.subresourceRange = {
				.aspectMask = HasDepthOrStencil(builder.mFormat) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
				.levelCount = builder.mNumMips,
				.layerCount = 1
			}
		};

		CHECK_VULKAN(vkCreateImageView(mVkDevice, &viewCreateInfo, nullptr, &texture->mVkImageView));

		SetResourceName(VK_OBJECT_TYPE_IMAGE, (u64)texture->mVkImage, texture->mName.ToCString());
		SetResourceName(VK_OBJECT_TYPE_IMAGE_VIEW, (u64)texture->mVkImageView, texture->mName.ToCString());

		/* Schedule binding */
		mBindlessResources.mResourcesToUpdate.Push({EResourceType::Texture, handle.GetIndex(), handle});
		if ((builder.mFlags & ETextureFlags::StorageImage) != 0)
		{
			mBindlessResources.mResourcesToUpdate.Push({EResourceType::RWTexture, handle.GetIndex(), handle});
		}

		return handle;
	}

	THandle<Sampler> GPUDevice::CreateSampler(const SamplerBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		const THandle<Sampler> handle = mSamplerPool.Acquire();
		Sampler* sampler = AccessSampler(handle);
		TURBO_CHECK(sampler);

		*sampler = {
			.mMinFilter = builder.mMinFilter,
			.mMagFilter = builder.mMagFilter,
			.mMipFilter = builder.mMipFilter,
			.mAddressMode = builder.mAddressMode,

			.mHandle = handle,
			.mName = builder.mName
		};

		const VkSamplerCreateInfo createInfo = {
			.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
			.pNext = nullptr,

			.magFilter = ToVkFilter(builder.mMagFilter),
			.minFilter = ToVkFilter(builder.mMinFilter),
			.mipmapMode = ToVkSamplerMipmapMode(builder.mMipFilter),

			.addressModeU = ToVkSamplerAddressMode(builder.mAddressMode),
			.addressModeV = ToVkSamplerAddressMode(builder.mAddressMode),
			.addressModeW = ToVkSamplerAddressMode(builder.mAddressMode),

			.anisotropyEnable = VK_FALSE,
			.compareEnable = VK_FALSE,

			.minLod = 0,
			.maxLod = VK_LOD_CLAMP_NONE,

			.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK,
			.unnormalizedCoordinates = VK_FALSE,
		};

		CHECK_VULKAN(vkCreateSampler(mVkDevice, &createInfo, nullptr, &sampler->mVkSampler));
		SetResourceName(VK_OBJECT_TYPE_SAMPLER, (u64)sampler->mVkSampler, builder.mName.ToCString());

		mBindlessResources.mResourcesToUpdate.Push({EResourceType::Sampler, handle.GetIndex(), handle});

		return handle;
	}

	THandle<Pipeline> GPUDevice::CreatePipeline(const PipelineBuilder& builder, THandle<Pipeline> handle)
	{
		TRACE_ZONE_SCOPED()

		/* Allocate pipeline */
		// NOTE(SS): This allows us to recreate pipepline without handle invalidation
		if (handle.IsValid() == false)
		{
			handle = mPipelinePool.Acquire();
		}
		TURBO_CHECK(handle)

		Pipeline* pipeline = mPipelinePool.Get(handle);
		TURBO_CHECK(pipeline)

		/* Create shader state */
		TURBO_CHECK_MSG(builder.mShaderStateBuilder.mSize > 0, "Empty shader stage.")

		ShaderState& shaderState = mShaderStates[handle.GetIndex()];
		shaderState.mModules.Empty();
		shaderState.mbGraphicsPipeline = builder.mShaderStateBuilder[0].mStage != VK_SHADER_STAGE_COMPUTE_BIT;

		TURBO_CHECK_MSG(shaderState.mbGraphicsPipeline || builder.mShaderStateBuilder.mSize == 1, "ComputePipeline supports only 1 compute shader.")

		TStaticStack<VkPipelineShaderStageCreateInfo, kMaxShaderStages> shaderStageCreateInfos;
		for (u32 stageId = 0; stageId < builder.mShaderStateBuilder.mSize; ++stageId)
		{
			const ShaderStage& shaderStage = builder.mShaderStateBuilder[stageId];
			VkShaderModule& module = shaderState.mModules.Push();
			module = mShaderComplier->CompileShader(mVkDevice, shaderStage);
			TURBO_CHECK(module);

			SetResourceName(VK_OBJECT_TYPE_SHADER_MODULE, (u64)module, shaderStage.mShaderName.ToCString());

			shaderStageCreateInfos.Push({
				.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
				.pNext = nullptr,
				.stage = shaderStage.mStage,
				.module = module,
				.pName = "main",
			});
		}

		mCachedPipelineBuilders[handle.GetIndex()] = builder;

		*pipeline = {
			.mHandle = handle,
			.mName = builder.mName
		};

		VkDescriptorSetLayout vkLayouts[kNumDescriptorSets];

		// Bind bindless descriptor set layout
		const DescriptorSetLayout* bindlessSetLayout = mDescriptorSetLayoutPool.Get(mBindlessResources.mLayout);
		TURBO_CHECK(bindlessSetLayout);
		vkLayouts[0] = bindlessSetLayout->mVkLayout;

		// Bind render graph descriptor set
		const DescriptorSetLayout* renderGraphSetLayout = mDescriptorSetLayoutPool.Get(mRenderGraphResources.mLayout);
		TURBO_CHECK(renderGraphSetLayout);
		vkLayouts[1] = renderGraphSetLayout->mVkLayout;

		VkPushConstantRange pushConstantRange = {
			.stageFlags = VK_SHADER_STAGE_ALL,
			.offset = 0,
			.size = builder.mPushConstantSize,
		};

		VkPipelineLayoutCreateInfo pipelineLayoutCreateInfo = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
			.pNext = nullptr,
			.setLayoutCount = kNumDescriptorSets,
			.pSetLayouts = vkLayouts,
			.pushConstantRangeCount = 1,
			.pPushConstantRanges = &pushConstantRange,
		};
		CHECK_VULKAN(vkCreatePipelineLayout(mVkDevice, &pipelineLayoutCreateInfo, nullptr, &pipeline->mVkLayout));

		if (shaderState.mbGraphicsPipeline)
		{
			VkGraphicsPipelineCreateInfo pipelineCreateInfo = {
				.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
				.stageCount = shaderStageCreateInfos.mSize,
				.pStages = shaderStageCreateInfos.mData,
				.layout = pipeline->mVkLayout,
			};

			/* Vertex input */
			const VkPipelineVertexInputStateCreateInfo vertexInputState = {
				.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
			};
			pipelineCreateInfo.pVertexInputState = &vertexInputState;

			/* Input Assembly */
			const VkPipelineInputAssemblyStateCreateInfo inputAssemblyState = {
				.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
				.topology = builder.mTopology,
			};
			pipelineCreateInfo.pInputAssemblyState = &inputAssemblyState;

			/* Color blending */
			const u32 numColorAttachments = builder.mPipelineRenderingBuilder.mColorAttachmentFormats.mSize;
			TURBO_CHECK(numColorAttachments == builder.mBlendStateBuilder.mSize)

			VkPipelineColorBlendAttachmentState colorBlendAttachments[kMaxColorAttachments];
			for (u32 stateId = 0; stateId < numColorAttachments; ++stateId)
			{
				const BlendState& blendState =
					stateId < builder.mBlendStateBuilder.mSize
					? builder.mBlendStateBuilder[stateId]
					: BlendState::CreateNoBlending();

				colorBlendAttachments[stateId] = {
					.blendEnable = ToVkBool(blendState.mbBlendEnabled),

					.srcColorBlendFactor = blendState.mSrcColorFactor,
					.dstColorBlendFactor = blendState.mDstColorFactor,
					.colorBlendOp = blendState.mColorOperator,

					.srcAlphaBlendFactor = blendState.mSrcAlphaFactor,
					.dstAlphaBlendFactor = blendState.mDstAlphaFactor,
					.alphaBlendOp = blendState.mAlphaOperator,

					.colorWriteMask = kRGBABits,
				};
			}

			const VkPipelineColorBlendStateCreateInfo colorBlending = {
				.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
				.attachmentCount = builder.mBlendStateBuilder.mSize,
				.pAttachments = colorBlendAttachments,
			};
			pipelineCreateInfo.pColorBlendState = &colorBlending;

			/* Depth Stencil */
			const VkPipelineDepthStencilStateCreateInfo depthStencil = {
				.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
				.depthTestEnable = ToVkBool(builder.mDepthStencilBuilder.mbEnableDepthTest),
				.depthWriteEnable = ToVkBool(builder.mDepthStencilBuilder.mbEnableWriteDepth),
				.depthCompareOp = builder.mDepthStencilBuilder.mDepthCompareOperator,
				.stencilTestEnable = ToVkBool(builder.mDepthStencilBuilder.mbEnableStencil),
				.minDepthBounds = 0.f,
				.maxDepthBounds = 1.f,
			};
			pipelineCreateInfo.pDepthStencilState = &depthStencil;

			if (builder.mDepthStencilBuilder.mbEnableStencil)
			{
				TURBO_UNINPLEMENTED()
			}

			/* MSAA */
			const VkPipelineMultisampleStateCreateInfo multisampleState = {
				.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
				.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
				.sampleShadingEnable = VK_FALSE,
			};
			pipelineCreateInfo.pMultisampleState = &multisampleState;

			/* Rasterizer state */
			const VkPipelineRasterizationStateCreateInfo rasterizationState = {
				.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
				.depthClampEnable = VK_FALSE,
				.rasterizerDiscardEnable = VK_FALSE,
				.polygonMode = VK_POLYGON_MODE_FILL,
				.cullMode = builder.mRasterizationBuilder.mCullMode,
				.frontFace = builder.mRasterizationBuilder.mFrontFace,
				.depthBiasEnable = VK_FALSE,
				.lineWidth = 1.f,
			};
			pipelineCreateInfo.pRasterizationState = &rasterizationState;

			/* Tesselation (unimplemented) */
			pipelineCreateInfo.pTessellationState = nullptr;

			/* Viewport state (default, overridden by dynamic state) */
			const VkPipelineViewportStateCreateInfo viewportState = {
				.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
				.viewportCount = 1,
				.scissorCount = 1,
			};
			pipelineCreateInfo.pViewportState = &viewportState;

			/* Dynamic states */
			const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
			const VkPipelineDynamicStateCreateInfo dynamicStateCreateInfo = {
				.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
				.dynamicStateCount = ArrayLen(dynamicStates),
				.pDynamicStates = dynamicStates,
			};
			pipelineCreateInfo.pDynamicState = &dynamicStateCreateInfo;

			const VkPipelineRenderingCreateInfo pipelineRenderingCreateInfo = {
		 		.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
				.colorAttachmentCount = numColorAttachments,
				.pColorAttachmentFormats = builder.mPipelineRenderingBuilder.mColorAttachmentFormats.mData,
				.depthAttachmentFormat = builder.mPipelineRenderingBuilder.mDepthAttachmentFormat,
			};
			pipelineCreateInfo.pNext = &pipelineRenderingCreateInfo;

			TURBO_CHECK_MSG(
				(numColorAttachments > 0 || builder.mPipelineRenderingBuilder.mDepthAttachmentFormat != VK_FORMAT_UNDEFINED),
				"Pipeline needs to have at least 1 attachment."
			)

			TRACE_ZONE(DriverCreatePipeline, "Driver: Create Pipeline")
			CHECK_VULKAN(vkCreateGraphicsPipelines(mVkDevice, nullptr, 1, &pipelineCreateInfo, nullptr, &pipeline->mVkPipeline));
			TRACE_ZONE_END(DriverCreatePipeline)

			pipeline->mVkBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
		}
		else
		{
			TURBO_CHECK(shaderStageCreateInfos.mSize == 1)
			VkComputePipelineCreateInfo pipelineCreateInfo = {
				.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
				.stage = shaderStageCreateInfos[0],
				.layout = pipeline->mVkLayout,
			};

			TRACE_ZONE(DriverCreatePipeline, "Driver: Create Pipeline")
			CHECK_VULKAN(vkCreateComputePipelines(mVkDevice, nullptr, 1, &pipelineCreateInfo, nullptr, &pipeline->mVkPipeline));
			TRACE_ZONE_END(DriverCreatePipeline)

			pipeline->mVkBindPoint = VK_PIPELINE_BIND_POINT_COMPUTE;
		}

		SetResourceName(VK_OBJECT_TYPE_PIPELINE, (u64)pipeline->mVkPipeline, builder.mName.ToCString());

		return handle;
	}

	THandle<DescriptorSetLayout> GPUDevice::CreateDescriptorSetLayout(const DescriptorSetLayoutBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		THandle<DescriptorSetLayout> handle = mDescriptorSetLayoutPool.Acquire();
		TURBO_CHECK(handle)

		DescriptorSetLayout* layout = mDescriptorSetLayoutPool.Get(handle);
		TURBO_CHECK(layout)
		layout->mHandle = handle;

		const u32 numBindings = builder.mBindings.mSize;
		VkDescriptorBindingFlags bindingFlags[kMaxDescriptorsPerSet];
		VkDescriptorSetLayoutBinding vkBindings[kMaxDescriptorsPerSet];

		for (u32 bindingId = 0; bindingId < numBindings; ++bindingId)
		{
			const Binding& builderBinding = builder.mBindings[bindingId];
			bindingFlags[bindingId] = builderBinding.mFlags;

			vkBindings[bindingId] = {
				.binding = builderBinding.mIndex,
				.descriptorType = builderBinding.mType,
				.descriptorCount = builderBinding.mCount,
				.stageFlags = VK_SHADER_STAGE_ALL,
			};
		}

		const VkDescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsCreateInfo = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
			.pNext = nullptr,
			.bindingCount = numBindings,
			.pBindingFlags = bindingFlags,
		};

		const VkDescriptorSetLayoutCreateInfo layoutCreateInfo = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
			.pNext = &bindingFlagsCreateInfo,
			.flags = builder.mFlags,
			.bindingCount = numBindings,
			.pBindings = vkBindings,
		};

		CHECK_VULKAN(vkCreateDescriptorSetLayout(mVkDevice, &layoutCreateInfo, nullptr, &layout->mVkLayout));

		return handle;
	}

	THandle<AccelerationStructure> GPUDevice::CreateBLAS(const BLASBuilder& builder)
	{
		THandle<AccelerationStructure> handle = mAccelerationStructurePool.Acquire();
		AccelerationStructure* blas = mAccelerationStructurePool.Get(handle);
		TURBO_CHECK(blas);

		*blas = {
			.mType = EAccelerationStructureType::BLAS,
			.mName = builder.mName,
		};

		const Buffer* vertexBuffer = AccessBuffer(builder.mVertexBuffer);
		const Buffer* indexBuffer = AccessBuffer(builder.mIndexBuffer);
		TURBO_CHECK(vertexBuffer && indexBuffer)

		const VkAccelerationStructureGeometryKHR geometry = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
			.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR,
			.geometry = {
				.triangles = {
					.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR,
					.vertexFormat = builder.mVertexFormat,
					.vertexData = {.deviceAddress = vertexBuffer->mDeviceAddress},
					.vertexStride = sizeof(glm::float3),
					.maxVertex = builder.mNumVertices - 1,
					.indexType = builder.mIndexType,
					.indexData = {.deviceAddress = indexBuffer->mDeviceAddress},
					.transformData = {},
				},
			},
		};

		VkAccelerationStructureBuildGeometryInfoKHR buildGeometryInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,
			.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
			.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR,
			.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR,
			.geometryCount = 1,
			.pGeometries = &geometry,
		};

		/* Calculate required sizes */
		u32 maxPrimitiveCount = builder.mNumVertices / 3;
		VkAccelerationStructureBuildSizesInfoKHR sizeInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR,
		};
		vkGetAccelerationStructureBuildSizesKHR(
			mVkDevice,
			VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
			&buildGeometryInfo,
			&builder.mNumVertices,
			&sizeInfo
		);

		/* Create storage buffer */
		const std::string storageBufferName = fmt::format("{}_Storage", builder.mName);
		blas->mBuffer = CreateBuffer({
			.mBufferFlags = EBufferFlags::AccelerationStructureStorage,
			.mSize = sizeInfo.accelerationStructureSize,
			.mName = builder.mName,
		});
		const Buffer* storageBuffer = AccessBuffer(blas->mBuffer);
		TURBO_CHECK(storageBuffer);

		/* Create blas */
		const VkAccelerationStructureCreateInfoKHR createInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR,
			.buffer = storageBuffer->mVkBuffer,
			.size = sizeInfo.accelerationStructureSize,
			.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
		};
		CHECK_VULKAN(vkCreateAccelerationStructureKHR(mVkDevice, &createInfo, nullptr, &blas->mVkAccelerationStructure))
		SetResourceName(VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR, (u64)blas->mVkAccelerationStructure, builder.mName.ToCString());

		/* Get blas device address */
		const VkAccelerationStructureDeviceAddressInfoKHR deviceAddressInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR,
			.accelerationStructure = blas->mVkAccelerationStructure
		};
		blas->mDeviceAddress = vkGetAccelerationStructureDeviceAddressKHR(mVkDevice, &deviceAddressInfo);
		TURBO_CHECK(blas->mDeviceAddress != 0)

		/* Create scratch data buffer */
		const BufferBuilder scratchBufferBuilder = BufferBuilder::CreateScratchBuffer(sizeInfo.buildScratchSize);
		const THandle<Buffer> scratchBufferHandle = CreateBuffer(scratchBufferBuilder);
		const Buffer* scratchBuffer = AccessBuffer(scratchBufferHandle);
		buildGeometryInfo.scratchData.deviceAddress = scratchBuffer->mDeviceAddress;

		/* Update build geometry info */
		buildGeometryInfo.dstAccelerationStructure = blas->mVkAccelerationStructure;

		/* Build BLAS synchronous */
		ImmediateSubmit([&](CommandBuffer* cmd)
		{
			const VkAccelerationStructureBuildRangeInfoKHR buildRangeInfo = {.primitiveCount = builder.mNumVertices / 3};
			const VkAccelerationStructureBuildRangeInfoKHR* buildRangeInfoPtr = &buildRangeInfo;
			vkCmdBuildAccelerationStructuresKHR(cmd->mVkCommandBuffer, 1, &buildGeometryInfo, &buildRangeInfoPtr);
		});

		DestroyBuffer(scratchBufferHandle);
		return handle;
	}

	THandle<AccelerationStructure> GPUDevice::CreateTLAS(const TLASBuilder& builder)
	{
		THandle<AccelerationStructure> handle = mAccelerationStructurePool.Acquire();
		AccelerationStructure* tlas = mAccelerationStructurePool.Get(handle);
		TURBO_CHECK(tlas);
		*tlas = {
			.mType = EAccelerationStructureType::TLAS,
			.mName = builder.mName
		};

		const VkAccelerationStructureGeometryKHR geometry = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
			.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR,
			.geometry = {
				.instances = {
					.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR,
					.arrayOfPointers = VK_FALSE,
				},
			},
		};

		const VkAccelerationStructureBuildGeometryInfoKHR buildGeometryInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,
			.geometryCount = 1,
			.pGeometries = &geometry
		};

		/* Calculate required sizes */
		VkAccelerationStructureBuildSizesInfoKHR sizeInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR,
		};
		vkGetAccelerationStructureBuildSizesKHR(
			mVkDevice,
			VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
			&buildGeometryInfo,
			&builder.mNumInstances,
			&sizeInfo
		);

		/* Create storage buffer */
		const std::string storageBufferName = fmt::format("{}_Storage", builder.mName);
		tlas->mBuffer = CreateBuffer(
			{.mBufferFlags = EBufferFlags::AccelerationStructureStorage,
			 .mSize = sizeInfo.accelerationStructureSize,
			 .mName = builder.mName}
		);
		const Buffer* storageBuffer = AccessBuffer(tlas->mBuffer);
		TURBO_CHECK(storageBuffer)

		/* Create TLAS */
		const VkAccelerationStructureCreateInfoKHR createInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR,
			.buffer = storageBuffer->mVkBuffer,
			.size = sizeInfo.accelerationStructureSize,
			.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR
		};

		CHECK_VULKAN(vkCreateAccelerationStructureKHR(mVkDevice, &createInfo, nullptr, &tlas->mVkAccelerationStructure));
		SetResourceName(VK_OBJECT_TYPE_ACCELERATION_STRUCTURE_KHR, (u64)tlas->mVkAccelerationStructure, builder.mName.ToCString());

		/* Get TLAS device address */
		const VkAccelerationStructureDeviceAddressInfoKHR deviceAddressInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR,
			.accelerationStructure = tlas->mVkAccelerationStructure
		};
		tlas->mDeviceAddress = vkGetAccelerationStructureDeviceAddressKHR(mVkDevice, &deviceAddressInfo);
		TURBO_CHECK(tlas->mDeviceAddress != 0)

		/* Find first free binding slot */
		i32 bindingIndex = mBindlessResources.mTLASBindingSlots.FindFirstZero();
		TURBO_CHECK(bindingIndex > 0);

		tlas->mBindingIndex = bindingIndex;
		mBindlessResources.mResourcesToUpdate.Push({EResourceType::TLAS, SafeTrunc<u32>(bindingIndex), handle});

		return handle;
	}

	void GPUDevice::CreateCommandBuffer(VkCommandPool vkCommandPool, FName mName, CommandBuffer* OutCommandBuffer)
	{
		const VkCommandBufferAllocateInfo allocateInfo = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			.pNext = nullptr,
			.commandPool = vkCommandPool,
			.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			.commandBufferCount = 1,
		};

		TURBO_CHECK(OutCommandBuffer)
		*OutCommandBuffer = {
			.mGpu = this,
			.mName = mName,
		};

		vkAllocateCommandBuffers(mVkDevice, &allocateInfo, &OutCommandBuffer->mVkCommandBuffer);
		SetResourceName(VK_OBJECT_TYPE_COMMAND_BUFFER, (u64)OutCommandBuffer->mVkCommandBuffer, mName.ToCString());
	}

	AccelerationStructureSizeInfo GPUDevice::CalculateTLASSize(const TLASBuilder& builder) const
	{
		const VkAccelerationStructureGeometryKHR geometry = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR,
			.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR,
			.geometry = {
				.instances = {
					.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR,
					.arrayOfPointers = false,
				},
			},
		};
		const VkAccelerationStructureBuildGeometryInfoKHR geometryInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR,
			.geometryCount = 1,
			.pGeometries = &geometry,
		};

		VkAccelerationStructureBuildSizesInfoKHR sizeInfo = {
			.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR,
		};
		vkGetAccelerationStructureBuildSizesKHR(
			mVkDevice,
			VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
			&geometryInfo,
			&builder.mNumInstances,
			&sizeInfo
		);

		return {
			.mAccelerationStructureSize = sizeInfo.accelerationStructureSize,
			.mBuildScratchSize = sizeInfo.buildScratchSize,
			.mUpdateScratchSize = sizeInfo.updateScratchSize
		};
	}

	void GPUDevice::DestroyBuffer(THandle<Buffer> handle)
	{
		Buffer* buffer = AccessBuffer(handle);
		TURBO_CHECK(buffer)
		TURBO_LOG(LogGPUDevice, Display, "Destroying {} buffer.", buffer->mName);

		GetDestroyQueue()->mBuffersToDestroy.Push(handle);
	}

	void GPUDevice::DestroyTexture(THandle<Texture> handle)
	{
		const Texture* texture = AccessTexture(handle);
		TURBO_CHECK(texture)
		TURBO_LOG(LogGPUDevice, Display, "Destroying {} texture.", texture->mName);

		GetDestroyQueue()->mTexturesToDestroy.Push(handle);
	}

	void GPUDevice::DestroySampler(THandle<Sampler> handle)
	{
		const Sampler* sampler = AccessSampler(handle);
		TURBO_CHECK(sampler)
		TURBO_LOG(LogGPUDevice, Display, "Destroying {} sampler.", sampler->mName);

		GetDestroyQueue()->mSamplersToDestroy.Push(handle);
	}

	void GPUDevice::DestroyPipeline(THandle<Pipeline> handle)
	{
		const Pipeline* pipeline = AccessPipeline(handle);
		TURBO_CHECK(pipeline);
		TURBO_LOG(LogGPUDevice, Display, "Destroying {} pipeline.", pipeline->mName);

		GetDestroyQueue()->mPipelinesToDestroy.Push(handle);
	}

	void GPUDevice::DestroyDescriptorSetLayout(THandle<DescriptorSetLayout> handle)
	{
		const DescriptorSetLayout* layout = AccessDescriptorSetLayout(handle);
		TURBO_CHECK(layout)
		TURBO_LOG(LogGPUDevice, Display, "Destroying {} descriptor layout.", handle.GetIndex());

		GetDestroyQueue()->mDescriptorSetLayoutsToDestroy.Push(handle);
	}

	void GPUDevice::DestroyAccelerationStructure(THandle<AccelerationStructure> handle)
	{
		const AccelerationStructure* accelerationStructure = AccessAccelerationStructure(handle);
		TURBO_CHECK(accelerationStructure)
		TURBO_LOG(LogGPUDevice, Display, "Destroying {} {}.", accelerationStructure->mName.ToCString(), ToString(accelerationStructure->mType));

		GetDestroyQueue()->mAccelerationStructuresToDestroy.Push(handle);
	}

	void GPUDevice::AddOnDestroyCallback(OnDestroyEvent::Delegate&& delegate)
	{
		GetDestroyQueue()->delegate.Add(MoveTemp(delegate));
	}

	void GPUDevice::CreateSwapchain(glm::uint2 newFramebufferSize)
	{
		TURBO_CHECK(mVkWindowSurface)

		mFramebufferSize = newFramebufferSize;

		TURBO_LOG(LogGPUDevice, Info, "Creating swapchain of size: {}", mFramebufferSize);

		/* Find best present mode */
		u32 presentModeCount = 32;
		VkPresentModeKHR supportedModes[32];
		CHECK_VULKAN(vkGetPhysicalDeviceSurfacePresentModesKHR(
			mVkPhysicalDevice,
			mVkWindowSurface,
			&presentModeCount,
			supportedModes
		));

		VkPresentModeKHR targetPresentMode = VK_PRESENT_MODE_FIFO_KHR;
		if (mbVSync == false && Algo::Contains(MakeView(supportedModes, presentModeCount), VK_PRESENT_MODE_IMMEDIATE_KHR))
		{
			targetPresentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
		}
		TURBO_LOG(LogGPUDevice, Info, "Selected present mode: {}", ToString(targetPresentMode));

		/* Create swapchain */
		vkb::SwapchainBuilder swapchainBuilder {mVkPhysicalDevice, mVkDevice, mVkWindowSurface};
		vkb::Result<vkb::Swapchain> buildSwapchainResult = swapchainBuilder
			.set_desired_present_mode(targetPresentMode)
			.set_desired_format({.format = VK_FORMAT_B8G8R8A8_SRGB, .colorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR})
			.set_desired_extent(mFramebufferSize.x, mFramebufferSize.y)
			.add_image_usage_flags(VK_IMAGE_USAGE_TRANSFER_DST_BIT)
			.set_desired_min_image_count(2)
			.build();
		TURBO_CHECK_MSG(buildSwapchainResult, "Cannot construct Swapchain. Reason: {}", buildSwapchainResult.error().message())

		vkb::Swapchain builtSwapchain = buildSwapchainResult.value();
		mVkSwapchain = builtSwapchain;
		mVkSurfaceFormat = { builtSwapchain.image_format, builtSwapchain.color_space };
		mPresentMode = builtSwapchain.present_mode;

		/* Create and fill Turbo Textures */
		const std::vector<VkImage> builtImages = builtSwapchain.get_images().value();
		const std::vector<VkImageView> builtImageViews = builtSwapchain.get_image_views().value();

		mNumSwapChainImages = builtSwapchain.image_count;
		TURBO_CHECK(mNumSwapChainImages <= kMaxFramesInFlight);

		const VkSemaphoreCreateInfo semaphoreCreateInfo = VkInit::SemaphoreCreateInfo();
		for (u32 imageId = 0; imageId < mNumSwapChainImages; ++imageId)
		{
			const THandle<Texture> handle = mTexturePool.Acquire();
			Texture* texture = mTexturePool.Get(handle);
			TURBO_CHECK(texture)
			*texture = {
				.mVkImage = builtImages[imageId],
				.mVkImageView = builtImageViews[imageId],
				.mFormat = mVkSurfaceFormat.format,
				.mWidth = SafeTrunc<u16>(mFramebufferSize.x),
				.mHeight = SafeTrunc<u16>(mFramebufferSize.y),
				.mHandle = handle
			};

			char imageName[128];
			StringUtils::SPrintf(MakeStringView(imageName), "SwapChain_%u", imageId);
			texture->mName = FName(imageName);
			SetResourceName(VK_OBJECT_TYPE_IMAGE, (u64)texture->mVkImage, imageName);
			SetResourceName(VK_OBJECT_TYPE_IMAGE_VIEW, (u64)texture->mVkImageView, imageName);

			mSwapChainImages[imageId] = handle;
			CHECK_VULKAN(vkCreateSemaphore(mVkDevice, &semaphoreCreateInfo, nullptr, &mSubmitSemaphores[imageId]));
		}
	}

	void GPUDevice::ResizeSwapChain(glm::uint2 newFramebufferSize)
	{
		WaitIdle();

		DestroySwapChain();
		CreateSwapchain(newFramebufferSize);

		mbRequestedSwapchainResize = false;
	}

	void GPUDevice::Shutdown(Engine* engine)
	{
		WaitIdle();

		TURBO_LOG(LogGPUDevice, Info, "Starting Gpu Device shutdown.")

		mShaderComplier->Shutdown(engine);

		/* Destroy render graph resources */
		DestroyDescriptorSetLayout(mRenderGraphResources.mLayout);
		vkDestroyDescriptorPool(mVkDevice, mRenderGraphResources.mVkPool, nullptr);

		/* Destroy bindless resources */
		DestroyDescriptorSetLayout(mBindlessResources.mLayout);
		vkDestroyDescriptorPool(mVkDevice, mBindlessResources.mVkPool, nullptr);

		/* Destroy Immediate Commands */
		vkDestroyFence(mVkDevice, mImmediateCommandsFence, nullptr);
		vkDestroyCommandPool(mVkDevice, mImmediateCommandsPool, nullptr);

		/* Destroy FramesInFlight */
		TURBO_LOG(LogGPUDevice, Info, "Destroying frames data")
		for (FrameInFlight& frameData : mFramesInFlightData)
		{
			vkDestroyFence(mVkDevice, frameData.mCommandBufferFence, nullptr);
			vkDestroySemaphore(mVkDevice, frameData.mImageSemaphore, nullptr);
			vkDestroyCommandPool(mVkDevice, frameData.mVkCommandPool, nullptr);
		}

		/* Flush Destroy Queues */
		FlushAllDestroyQueues();

		/* Destroy Swap Chain */
		DestroySwapChain();

		mShaderComplier->Shutdown(engine);

		/* Check are all textures and buffers destroyed */
#if TURBO_BUILD_DEVELOPMENT
		mTexturePool.ForEachEntry([&](THandle<Texture> hande) {
			TURBO_CHECK_MSG(false, "Texture `{}` was not freed.", AccessTexture(hande)->mName)
		});
		mBufferPool.ForEachEntry([&](THandle<Buffer> hande) {
			TURBO_CHECK_MSG(false, "Buffer `{}` was not freed.", AccessBuffer(hande)->mName)
		});
#endif // TURBO_BUILD_DEVELOPMENT

		/* Destroy profiler */
#if WITH_PROFILER
		TRACE_DESTROY_GPU_CTX(mTraceGpuCtx);
#endif // WITH_PROFILER

		/* Destroy rest of the vulkan objects */
		vmaDestroyAllocator(mVmaAllocator);
		vkDestroyDevice(mVkDevice, nullptr);
		// TODO(SS): Move this to the window
		engine->mWindow->DestroyVulkanSurface(mVkInstance, mVkWindowSurface);
#if WITH_VALIDATION_LAYERS
		vkDestroyDebugUtilsMessengerEXT(mVkInstance, mVkDebugUtilsMessenger, nullptr);
#endif // TURBO_BUILD_SHIPPING
		vkDestroyInstance(mVkInstance, nullptr);
	}

	bool GPUDevice::BeginFrame(Engine* engine)
	{
		TRACE_ZONE_SCOPED()

		FrameInFlight* frameData = GetFrameData();

		/* Wait for previous frame fence, and reset it */
		CHECK_VULKAN(vkWaitForFences(mVkDevice, 1, &frameData->mCommandBufferFence, VK_TRUE, kDefaultTimeout))
		CHECK_VULKAN(vkResetFences(mVkDevice, 1, &frameData->mCommandBufferFence))

		/* Resize swap chain  */
		if (mbRequestedSwapchainResize)
		{
			ResizeSwapChain(engine->mWindow->GetFrameBufferSize());
		}

		/* Flush destroy queues  */
		FlushDestroyQueue(frameData->mDestroyQueue);

		/* Acquire next swapchain image */
		const VkResult acquireResult = vkAcquireNextImageKHR(
			mVkDevice,
			mVkSwapchain,
			kMaxTimeout,
			frameData->mImageSemaphore,
			nullptr,
			&mCurrentSwapchainImageIndex
		);

		if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR)
		{
			mbRequestedSwapchainResize = true;
			return false;
		}
		CHECK_VULKAN(acquireResult)

		/* Reset command pool */
		CHECK_VULKAN(vkResetCommandPool(mVkDevice, frameData->mVkCommandPool, 0))

		frameData->mCmd.Begin();

		return true;
	}

	bool GPUDevice::PresentFrame()
	{
		TRACE_ZONE_SCOPED()

		FrameInFlight* frameData = GetFrameData();
		CommandBuffer& cmd = frameData->mCmd;

		TRACE_GPU_COLLECT(mTraceGpuCtx, &cmd);

		cmd.End();

		/* Update bindless resources */
		{
			TRACE_ZONE_SCOPED_N("Update bindless resources")

			TStaticStack<VkWriteDescriptorSet, kTexturePoolSize * 2> descriptorWrites;
			AllocateStaticArena(localArena, 128 * Memory::kKibi);

			for (const BindlessResourceUpdateRequest& request : mBindlessResources.mResourcesToUpdate)
			{
				VkWriteDescriptorSet writeDescriptorSet = {
					.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
					.dstSet = mBindlessResources.mVkSet,
					.dstArrayElement = request.mBindingIndex,
					.descriptorCount = 1,
				};

				switch (request.mType)
				{
				case EResourceType::RWTexture:
				{
					const Texture* textureToBind = AccessTexture(THandle<Texture>(request.mHandle));
					writeDescriptorSet.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
					writeDescriptorSet.dstBinding = BindlessResourcesBindings::kStorageImage;

					VkDescriptorImageInfo* imageInfo = localArena.Allocate<VkDescriptorImageInfo>();
					*imageInfo = {
						.imageView = textureToBind->mVkImageView,
						.imageLayout = VK_IMAGE_LAYOUT_GENERAL,
					};

					writeDescriptorSet.pImageInfo = imageInfo;

					descriptorWrites.Push(writeDescriptorSet);
					break;
				}
				case EResourceType::Texture:
				{
					const Texture* textureToBind = AccessTexture(THandle<Texture>(request.mHandle));
					writeDescriptorSet.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
					writeDescriptorSet.dstBinding = BindlessResourcesBindings::kSampledImage;

					VkDescriptorImageInfo* imageInfo = localArena.Allocate<VkDescriptorImageInfo>();
					*imageInfo = {
						.imageView = textureToBind->mVkImageView,
						.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
					};

					writeDescriptorSet.pImageInfo = imageInfo;

					descriptorWrites.Push(writeDescriptorSet);
					break;
				}
				case EResourceType::Sampler:
				{
					const Sampler* samplerToBind = AccessSampler(THandle<Sampler>(request.mHandle));
					writeDescriptorSet.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
					writeDescriptorSet.dstBinding = BindlessResourcesBindings::kSampler;

					VkDescriptorImageInfo* imageInfo = localArena.Allocate<VkDescriptorImageInfo>();
					*imageInfo = {
						.sampler = samplerToBind->mVkSampler,
						.imageLayout = VK_IMAGE_LAYOUT_UNDEFINED,
					};

					writeDescriptorSet.pImageInfo = imageInfo;

					descriptorWrites.Push(writeDescriptorSet);
					break;
				}
				case Turbo::EResourceType::TLAS:
				{
					const AccelerationStructure* asToBind = AccessAccelerationStructure(THandle<AccelerationStructure>(request.mHandle));
					writeDescriptorSet.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
					writeDescriptorSet.dstBinding = BindlessResourcesBindings::kTLAS;

					VkWriteDescriptorSetAccelerationStructureKHR* asWrite = localArena.Allocate<VkWriteDescriptorSetAccelerationStructureKHR>();
					*asWrite = {
						.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR,
						.accelerationStructureCount = 1,
						.pAccelerationStructures = &asToBind->mVkAccelerationStructure,
					};
					writeDescriptorSet.pNext = asWrite;

					descriptorWrites.Push(writeDescriptorSet);
					break;
				}
				InvalidDefaultCase;
				}
			}

			if (descriptorWrites.IsEmpty() == false)
			{
				vkUpdateDescriptorSets(mVkDevice, descriptorWrites.mSize, descriptorWrites.mData, 0, nullptr);
			}


			mBindlessResources.mResourcesToUpdate.Empty();
		}

		/* Submit command buffer */
		{
			TRACE_ZONE_SCOPED_N("Vulkan Present Frame")

			const VkSemaphore submitSemaphore = mSubmitSemaphores[mCurrentSwapchainImageIndex];

			const VkCommandBufferSubmitInfo bufferSubmitInfo = VkInit::CommandBufferSubmitInfo(cmd.mVkCommandBuffer);
			const VkSemaphoreSubmitInfo waitSemaphore = VkInit::SemaphoreSubmitInfo(frameData->mImageSemaphore, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
			const VkSemaphoreSubmitInfo signalSemaphore = VkInit::SemaphoreSubmitInfo(submitSemaphore, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT);
			const VkSubmitInfo2 submitInfo = VkInit::SubmitInfo(bufferSubmitInfo, &signalSemaphore, &waitSemaphore);
			TRACE_ZONE(QueueSubmit, "Vulkan Queue Submit (Wait for GPU)")
			CHECK_VULKAN(vkQueueSubmit2(mVkGraphicsQueue, 1, &submitInfo, frameData->mCommandBufferFence));
			TRACE_ZONE_END(QueueSubmit)

			// Present swapchain texture
			const VkPresentInfoKHR presentInfo = {
				.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
				.waitSemaphoreCount = 1,
				.pWaitSemaphores = &submitSemaphore,
				.swapchainCount = 1,
				.pSwapchains = &mVkSwapchain,
				.pImageIndices = &mCurrentSwapchainImageIndex,
			};

			VkResult presentResult = vkQueuePresentKHR(mVkGraphicsQueue, &presentInfo);

			if (presentResult == VK_ERROR_OUT_OF_DATE_KHR || presentResult == VK_SUBOPTIMAL_KHR)
			{
				mbRequestedSwapchainResize = true;
				return false;
			}

			CHECK_VULKAN(presentResult)
		}

		mFrameInFlight = (mFrameInFlight + 1) % mNumSwapChainImages;
		++mNumRenderedFrames;

		return true;
	}

	void GPUDevice::WaitIdle() const
	{
		TRACE_ZONE_SCOPED()
		CHECK_VULKAN(vkDeviceWaitIdle(mVkDevice));
	}

	void GPUDevice::ImmediateSubmitBegin()
	{
		TRACE_ZONE_SCOPED_N("Immediate submit")

		CHECK_VULKAN(vkResetFences(mVkDevice, 1, &mImmediateCommandsFence))
		CHECK_VULKAN(vkResetCommandPool(mVkDevice, mImmediateCommandsPool, 0))

		mImmediateCommandsBuffer.Begin();
	}

	void GPUDevice::ImmediateSubmitEnd()
	{
		mImmediateCommandsBuffer.End();

		const VkCommandBufferSubmitInfo bufferSubmitInfo = VkInit::CommandBufferSubmitInfo(mImmediateCommandsBuffer.mVkCommandBuffer);
		const VkSubmitInfo2 submitInfo = VkInit::SubmitInfo(bufferSubmitInfo, nullptr, nullptr);

		CHECK_VULKAN(vkQueueSubmit2(mVkGraphicsQueue, 1, &submitInfo, mImmediateCommandsFence))
		CHECK_VULKAN(vkWaitForFences(mVkDevice, 1, &mImmediateCommandsFence, VK_TRUE, kDefaultTimeout))
	}

	void GPUDevice::SubmitMainCommandBufferAndWaitIdle()
	{
		TRACE_ZONE_SCOPED()

		FrameInFlight* frameData = GetFrameData();
		CommandBuffer& cmd = frameData->mCmd;
		cmd.End();

		const VkCommandBufferSubmitInfo cmdSubmitInfo = VkInit::CommandBufferSubmitInfo(cmd.mVkCommandBuffer);
		const VkSubmitInfo2 submitInfo = VkInit::SubmitInfo(cmdSubmitInfo, nullptr, nullptr);

		CHECK_VULKAN(vkQueueSubmit2(mVkGraphicsQueue, 1, &submitInfo, frameData->mCommandBufferFence))
		CHECK_VULKAN(vkWaitForFences(mVkDevice, 1, &frameData->mCommandBufferFence, VK_TRUE, kDefaultTimeout))
		CHECK_VULKAN(vkResetFences(mVkDevice, 1, &frameData->mCommandBufferFence))

		cmd.Begin();
	}

	void GPUDevice::DestroySwapChain()
	{
		vkDestroySwapchainKHR(mVkDevice, mVkSwapchain, nullptr);

		for (u32 imageId = 0; imageId < mNumSwapChainImages; ++imageId)
		{
			Texture* texture = AccessTexture(mSwapChainImages[imageId]);
			TURBO_CHECK(texture)
			vkDestroyImageView(mVkDevice, texture->mVkImageView, nullptr);
			mTexturePool.Release(mSwapChainImages[imageId]);

			vkDestroySemaphore(mVkDevice, mSubmitSemaphores[imageId], nullptr);

			mSwapChainImages[imageId] = {};
		}

		mNumSwapChainImages = 0;
	}

	void GPUDevice::FlushAllDestroyQueues()
	{
		for (FrameInFlight& frameData : mFramesInFlightData)
		{
			FlushDestroyQueue(frameData.mDestroyQueue);
		}
	}

	void GPUDevice::FlushDestroyQueue(DestroyQueue& queue)
	{
		/* Destroy Acceleration structures */
		{
			for (THandle<AccelerationStructure> asHandle : queue.mAccelerationStructuresToDestroy)
			{
				AccelerationStructure* as = AccessAccelerationStructure(asHandle);
				TURBO_CHECK(as)
				vkDestroyAccelerationStructureKHR(mVkDevice, as->mVkAccelerationStructure, nullptr);

				queue.mBuffersToDestroy.Push(as->mBuffer);

				if (as->mType == EAccelerationStructureType::TLAS)
				{
					mBindlessResources.mTLASBindingSlots.Set(as->mBindingIndex, false);
				}

				as->mHandle = {};
				mAccelerationStructurePool.Release(asHandle);
			}

			queue.mAccelerationStructuresToDestroy.Empty();
		}

		/* Destroy buffers */
		{
			for (THandle<Buffer> bufferHandle : queue.mBuffersToDestroy)
			{
				Buffer* buffer = AccessBuffer(bufferHandle);
				TURBO_CHECK(buffer)
				vmaDestroyBuffer(mVmaAllocator, buffer->mVkBuffer, buffer->mAllocation);

				buffer->mHandle = {};
				mBufferPool.Release(bufferHandle);
			}

			queue.mBuffersToDestroy.Empty();
		}

		/* Destroy textures */
		{
			for (THandle<Texture> textureHandle : queue.mTexturesToDestroy)
			{
				Texture* texture = AccessTexture(textureHandle);
				TURBO_CHECK(texture)
				vkDestroyImageView(mVkDevice, texture->mVkImageView, nullptr);
				vmaDestroyImage(mVmaAllocator, texture->mVkImage, texture->mAllocation);

				texture->mHandle = {};
				mTexturePool.Release(textureHandle);
			}

			queue.mTexturesToDestroy.Empty();
		}

		/* Destroy samplers */
		{
			for (THandle<Sampler> samplerHandle : queue.mSamplersToDestroy)
			{
				Sampler* sampler = AccessSampler(samplerHandle);
				TURBO_CHECK(sampler)
				vkDestroySampler(mVkDevice, sampler->mVkSampler, nullptr);

				sampler->mHandle = {};
				mSamplerPool.Release(samplerHandle);
			}

			queue.mSamplersToDestroy.Empty();
		}

		/* Destroy pipelines */
		{
			for (THandle<Pipeline> pipelineHandle : queue.mPipelinesToDestroy)
			{
				Pipeline* pipeline = AccessPipeline(pipelineHandle);
				TURBO_CHECK(pipeline)
				vkDestroyPipelineLayout(mVkDevice, pipeline->mVkLayout, nullptr);
				vkDestroyPipeline(mVkDevice, pipeline->mVkPipeline, nullptr);

				ShaderState& shaderState = mShaderStates[pipeline->mHandle.GetIndex()];
				for (VkShaderModule shaderModule : shaderState.mModules)
				{
					queue.mShaderStagesToDestroy.Push(shaderModule);
				}
				mShaderStates[pipeline->mHandle.GetIndex()].mModules.Empty();
				mCachedPipelineBuilders[pipeline->mHandle.GetIndex()] = {};

				pipeline->mHandle = {};
				mPipelinePool.Release(pipelineHandle);
			}
			queue.mPipelinesToDestroy.Empty();
		}

		/* Destroy Shader stages */
		{
			for (VkShaderModule& module : queue.mShaderStagesToDestroy)
			{
				vkDestroyShaderModule(mVkDevice, module, nullptr);
			}

			queue.mShaderStagesToDestroy.Empty();
		}

		/* Destroy descriptor set layouts */
		{
			for (THandle<DescriptorSetLayout> layoutHandle : queue.mDescriptorSetLayoutsToDestroy)
			{
				DescriptorSetLayout* layout = AccessDescriptorSetLayout(layoutHandle);
				TURBO_CHECK(layout)
				vkDestroyDescriptorSetLayout(mVkDevice, layout->mVkLayout, nullptr);

				layout->mHandle = {};
				mDescriptorSetLayoutPool.Release(layoutHandle);
			}

			queue.mDescriptorSetLayoutsToDestroy.Empty();
		}

		queue.delegate.Broadcast();
	}

	void GPUDevice::UploadTextureUsingStagingBuffer(THandle<Texture> handle, TArrayView<const u8> data)
	{
		/* Create staging buffer */
		const BufferBuilder stagingBufferBuilder = BufferBuilder::CreateStagingBuffer(data.mSize);

		const THandle<Buffer> stagingBuffer = CreateBuffer(stagingBufferBuilder);
		void* stagingMappedAddress = AccessBuffer(stagingBuffer)->mMappedAddress;
		Memory::Memcpy(stagingMappedAddress, data.mBegin, data.mSize);

		/* copy buffer to image */
		ImmediateSubmit([&](CommandBuffer* cmd)
		{
			cmd->TransitionTexture(handle, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
			cmd->CopyBufferToTexture(stagingBuffer, handle, 0, 0);
			cmd->TransitionTexture(handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
		});

		DestroyBuffer(stagingBuffer);
	}

	void GPUDevice::SetResourceName(VkObjectType type, u64 handle, const char* name)
	{
#if WITH_DEBUG_RENDERING_FEATURES
		VkDebugUtilsObjectNameInfoEXT nameInfo = {
			.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT,
			.objectType = type,
			.objectHandle = handle,
			.pObjectName = name,
		};
		vkSetDebugUtilsObjectNameEXT(mVkDevice, &nameInfo);
#endif // WITH_DEBUG_RENDERING_FEATURES
	}

	VkBool32 GPUDevice::ValidationLayerCallback(
		VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
		VkDebugUtilsMessageTypeFlagsEXT messageType,
		const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
		void* userData
		)
	{
		if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT)
		{
			TURBO_LOG(LogGPUDevice, Display, "{}", callbackData->pMessage)
		}
		else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT)
		{
			// Messages with info severity are very verbose, so I reduced its verbosity to display.
			TURBO_LOG(LogGPUDevice, Display, "{}", callbackData->pMessage)
		}
		else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
		{
			TURBO_LOG(LogGPUDevice, Warn, "{}", callbackData->pMessage)
		}
		else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
		{
			TURBO_LOG(LogGPUDevice, Error, "{}", callbackData->pMessage)
			TURBO_DEBUG_BREAK();
		}

		return VK_FALSE;
	}

} // Turbo
