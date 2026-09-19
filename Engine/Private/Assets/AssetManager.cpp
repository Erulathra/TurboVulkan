#include "Assets/AssetManager.h"

#include "Assets/StaticMesh.h"
#include "Core/Engine.h"
#include "Core/FileSystem.h"
#include "Graphics/GPUDevice.h"

#include "ProfilingMacros.h"
#include "fastgltf/core.hpp"
#include "fastgltf/glm_element_traits.hpp"
#include "fastgltf/tools.hpp"

#include "dds.hpp"
#include "Assets/EngineResources.h"
#include "Assets/GLTFHelpers.h"
#include "Core/CoreUtils.h"
#include "World/World.h"

#ifndef RAY_TRACING_ENABLED
#define RAY_TRACING_ENABLED 1
#endif // defined RAY_TRACING_ENABLED

namespace
{
	void LogGLTFError(std::string_view message, fastgltf::Error error)
	{
		TURBO_LOG(LogMeshLoading, Error, "{} Error: {} Message: {}", message, fastgltf::getErrorName(error), fastgltf::getErrorMessage(error));
	}
}

namespace Turbo
{
	constexpr const char* kPositionName = "POSITION";
	constexpr const char* kNormalName   = "NORMAL";
	constexpr const char* kTangentName  = "TANGENT";
	constexpr const char* kUVName       = "TEXCOORD_0";
	constexpr const char* kColorName    = "COLOR_0";

	FBounds FindBounds(const fastgltf::Asset& meshAsset, const FMeshLoadSettings& meshLoadSettings)
	{
		const fastgltf::Mesh& gltfMesh = meshAsset.meshes[meshLoadSettings.mMeshIndex];
		const fastgltf::Primitive& gltfSubmesh = gltfMesh.primitives[meshLoadSettings.mSubMeshIndex];

		FBounds bounds = {};

		if (auto attribute = gltfSubmesh.findAttribute(kPositionName);
			attribute != gltfSubmesh.attributes.cend())
		{
			const fastgltf::Accessor& accessor = meshAsset.accessors[attribute->accessorIndex];
			fastgltf::iterateAccessor<glm::float3>(meshAsset, accessor, [&](const glm::float3& rawVertex)
			{
				const glm::float3 vertex{rawVertex.x, rawVertex.y, -rawVertex.z};

				bounds.mMin = glm::min(bounds.mMin, vertex);
				bounds.mMax = glm::max(bounds.mMax, vertex);
			});

			const glm::float3 center = (bounds.mMin + bounds.mMax) * 0.5f;
			fastgltf::iterateAccessor<glm::float3>(meshAsset, accessor, [&](const glm::float3& rawVertex)
			{
				const glm::float3 vertex{rawVertex.x, rawVertex.y, -rawVertex.z};

				bounds.mMin = glm::min(bounds.mMin, vertex);
				bounds.mMax = glm::max(bounds.mMax, vertex);
				bounds.mRadiusSquared = glm::max(bounds.mRadiusSquared, glm::length2(vertex - center));
			});

			bounds.mRadius = glm::sqrt(bounds.mRadiusSquared);
		}

		return bounds;
	}

	template<typename ComponentType, typename ProcessFunction>
	void LoadComponentBuffer(
	   GPUDevice* gpu,
		const fastgltf::Asset& meshAsset,
		const FMeshLoadSettings& meshLoadSettings,
		THandle<Buffer>& outBuffer,
		DeviceAddress& outDeviceAddress,
		std::string_view attributeName,
		EBufferFlags::Type additionalBufferFlags,
		ProcessFunction processFunction
		)
	{
		const fastgltf::Mesh& gltfMesh = meshAsset.meshes[meshLoadSettings.mMeshIndex];
		const fastgltf::Primitive& gltfSubmesh = gltfMesh.primitives[meshLoadSettings.mSubMeshIndex];

		if (auto attribute = gltfSubmesh.findAttribute(attributeName);
			attribute != gltfSubmesh.attributes.cend())
		{
			const fastgltf::Accessor& accessor = meshAsset.accessors[attribute->accessorIndex];

			std::vector<ComponentType> componentData;
			componentData.reserve(accessor.count);

			fastgltf::iterateAccessor<ComponentType>(
				meshAsset, accessor, [&](const ComponentType& vertex)
				{
					componentData.push_back(std::invoke(processFunction, vertex));
				});

			outBuffer = gpu->CreateBuffer({
				.mBufferFlags = EBufferFlags::StorageBuffer | additionalBufferFlags,
				.mSize = componentData.size() * sizeof(ComponentType),
				.mInitialData = componentData.data(),
				.mName = FName(fmt::format("{}_{}", gltfMesh.name, attributeName)),
			});

			Buffer* outBufferData = gpu->AccessBuffer(outBuffer);
			outDeviceAddress = outBufferData->mDeviceAddress;
		}
	}

	void FAssetManager::Init(GPUDevice* gpu)
	{
	   mGPU = gpu;

		mMeshPointersPool = gpu->CreateBuffer({
			.mBufferFlags = EBufferFlags::StorageBuffer,
			.mSize = kMaxMeshes * sizeof(FMeshData),
			.mName = FName("MeshPointers"),
		});

		mBoundsPool = gpu->CreateBuffer({
			.mBufferFlags = EBufferFlags::StorageBuffer,
			.mSize = kMaxMeshes * sizeof(FBounds),
			.mName = FName("MeshBounds"),
		});

		EngineResources::LoadPlaceholders();
	}

	void FAssetManager::Destroy(GPUDevice* gpu) const
	{
		gpu->DestroyBuffer(mMeshPointersPool);
		gpu->DestroyBuffer(mBoundsPool);
	}

	THandle<FMesh> FAssetManager::LoadMesh(FName assetPath, const FMeshLoadSettings& meshLoadSettings)
	{
		FAssetHash assetHash = 0;
		CoreUtils::HashCombine(assetHash, assetPath, meshLoadSettings.mMeshIndex, meshLoadSettings.mSubMeshIndex);
		if (THandle<FMesh> cachedAsset = FindCachedAsset<FMesh>(assetHash))
		{
			return cachedAsset;
		}

		std::filesystem::path fsPath(assetPath.ToString());
		const std::filesystem::path fileExtension = fsPath.extension();
		if (fileExtension == ".gltf" || fileExtension == ".glb")
		{
			// This method is as much naive as it can be, but for now it should last.
			TURBO_LOG(LogMeshLoading, Info, "Loading GLTF mesh. ({})", assetPath.ToString())

			FTurboGLTFDataBuffer dataBuffer = FTurboGLTFDataBuffer::Load(fsPath.string());

			fastgltf::Parser parser;
			fastgltf::Expected<fastgltf::Asset> meshAsset = parser.loadGltf(dataBuffer, assetPath.ToCString(), fastgltf::Options::GenerateMeshIndices);
			if (meshAsset.error() != fastgltf::Error::None)
			{
				LogGLTFError("Parsing error.", meshAsset.error());
				return {};
			}

			GLTF::LoadExternalBuffers(meshAsset.get(), assetPath.ToString());

			return LoadMeshGLTF(assetPath, meshLoadSettings, meshAsset.get());
		}

		TURBO_LOG(LogMeshLoading, Error, "Unsupported mesh format: {}", fileExtension.string());
		return {};
	}

	THandle<FMesh> FAssetManager::LoadMeshGLTF(FName assetPath, const FMeshLoadSettings& meshLoadSettings, fastgltf::Asset& loadedAsset)
	{
		FAssetHash assetHash = 0;
		CoreUtils::HashCombine(assetHash, assetPath, meshLoadSettings.mMeshIndex, meshLoadSettings.mSubMeshIndex);
		if (THandle<FMesh> cachedAsset = FindCachedAsset<FMesh>(assetHash))
		{
			return cachedAsset;
		}

		TRACE_ZONE_SCOPED_FORMAT(LoadMesh, "Load GLTF Mesh ({})", assetPath.ToString())

		fastgltf::Mesh& gltfMesh = loadedAsset.meshes[meshLoadSettings.mMeshIndex];
		fastgltf::Primitive& glftSubMesh = gltfMesh.primitives[meshLoadSettings.mSubMeshIndex];

		const std::string meshNamePostFix =
			gltfMesh.primitives.size() > 1 ? fmt::format("_{}", meshLoadSettings.mSubMeshIndex) : "";
		TURBO_LOG(LogMeshLoading, Info, "Loading Mesh {}{}", gltfMesh.name, meshNamePostFix);

		const std::filesystem::path filePath(assetPath.ToString());

		THandle<FMesh> meshHandle = mMeshPool.Acquire();
		FMesh* mesh = mMeshPool.Get(meshHandle);
		mesh->mName = FName(fmt::format("{}_I{}_S{}", filePath.filename().string(), meshLoadSettings.mMeshIndex, meshLoadSettings.mSubMeshIndex));
		mesh->mAssetHash = assetHash;

		TURBO_CHECK(glftSubMesh.indicesAccessor.has_value())
		FMeshData meshData = {
			.mIndex = meshHandle.GetIndex()
		};

		{
			const fastgltf::Accessor& indicesAccessor = loadedAsset.accessors[glftSubMesh.indicesAccessor.value()];

			std::vector<u32> indices;
			indices.reserve(indicesAccessor.count);
			mesh->mVertexCount = indicesAccessor.count;
			meshData.mVertexCount = indicesAccessor.count;

			fastgltf::iterateAccessor<u32>(loadedAsset, indicesAccessor, [&](u32 index)
			{
				indices.push_back(index);
			});

			mesh->mIndexBuffer = mGPU->CreateBuffer({
				.mBufferFlags = EBufferFlags::IndexBuffer | EBufferFlags::AccelerationStructureInput,
				.mSize = indices.size() * sizeof(u32),
				.mName = FName(fmt::format("{}_INDICES", loadedAsset.meshes.front().name)),
			});
			Buffer* indicesBuffer = mGPU->AccessBuffer(mesh->mIndexBuffer);
			TURBO_CHECK(indicesBuffer);

			meshData.mIndexBuffer = indicesBuffer->mDeviceAddress;
		}

		LoadComponentBuffer<glm::float3>(
			mGPU, loadedAsset, meshLoadSettings, mesh->mPositionBuffer, meshData.mPositionBuffer, kPositionName, EBufferFlags::AccelerationStructureInput,
			[](const glm::float3& position)
			{
				return glm::float3(position.x, position.y, -position.z);
			});
		LoadComponentBuffer<glm::float3>(
			mGPU, loadedAsset, meshLoadSettings, mesh->mNormalBuffer, meshData.mNormalBuffer, kNormalName, EBufferFlags::None,
			[](const glm::float3& normal)
			{
				return glm::float3(normal.x, normal.y, -normal.z);
			});
		LoadComponentBuffer<glm::float2>(
			mGPU, loadedAsset, meshLoadSettings, mesh->mUVBuffer, meshData.mUVBuffer, kUVName, EBufferFlags::None,
			[](const glm::float2& vertex)
			{
				return vertex;
			});

		LoadComponentBuffer<glm::float4>(
			mGPU, loadedAsset, meshLoadSettings, mesh->mTangentBuffer, meshData.mTangentBuffer, kTangentName, EBufferFlags::None,
			[](const glm::float4& tangent)
			{
				return glm::float4(tangent.x, tangent.y, -tangent.z, -tangent.w);
			});
		// TODO: Generate tangents if not valid
		TURBO_CHECK(mesh->mTangentBuffer);

		const FBounds boundingBox = FindBounds(loadedAsset, meshLoadSettings);

		mGPU->ImmediateSubmit(FOnImmediateSubmit::CreateLambda([&](CommandBuffer& cmd)
		{
			const BufferBuilder stagingBufferBuilder = BufferBuilder::CreateStagingBuffer(
				nullptr,
				sizeof(FMeshData) + sizeof(FBounds)
			);
			const THandle<Buffer> stagingBufferHandle = mGPU->CreateBuffer(stagingBufferBuilder);
			const Buffer* stagingBuffer = mGPU->AccessBuffer(stagingBufferHandle);

			std::memcpy(stagingBuffer->mMappedAddress, &meshData, sizeof(FMeshData));
			std::memcpy(stagingBuffer->mMappedAddress + sizeof(FMeshData), &boundingBox, sizeof(FBounds));

			// Update mesh data
			cmd.CopyBuffer({
				.mSrc = stagingBufferHandle,
				.mDst = mMeshPointersPool,
				.mDstOffset = sizeof(FMeshData) * meshHandle.GetIndex(),
				.mSize = sizeof(FMeshData)
			});

			// Update bounds
			cmd.CopyBuffer({
				.mSrc = stagingBufferHandle,
				.mSrcOffset = sizeof(FMeshData),
				.mDst = mBoundsPool,
				.mDstOffset = sizeof(FBounds) * meshHandle.GetIndex(),
				.mSize = sizeof(FBounds)
			});

			mGPU->DestroyBuffer(stagingBufferHandle);
		}));

#if RAY_TRACING_ENABLED
		TURBO_LOG(LogMeshLoading, Info, "Building BLAS", gltfMesh.name);
		const BLASBuilder builder = {
			.mVertexBuffer = mesh->mPositionBuffer,
			.mIndexBuffer = mesh->mIndexBuffer,
			.mNumVertices = mesh->mVertexCount,
			.mName = FName(gltfMesh.name)
		};
		mesh->mBlas = mGPU->CreateBLAS(builder);
#endif // else RAY_TRACING_ENABLED

		if (meshLoadSettings.mOwner != nullptr)
		{
			meshLoadSettings.mOwner->mLoadedMeshes.Push(meshHandle);
		}

		mAssetCache[assetHash] = meshHandle;
		return meshHandle;
	}

	DeviceAddress FAssetManager::GetMeshPointersAddress(THandle<FMesh> handle) const
	{
		TURBO_CHECK(handle);

		const Buffer* pointersPoolBuffer = mGPU->AccessBuffer(mMeshPointersPool);
		TURBO_CHECK(pointersPoolBuffer);

		const DeviceAddress memoryOffset = sizeof(FMeshData) * handle.GetIndex();
		TURBO_CHECK(memoryOffset < pointersPoolBuffer->mDeviceSize);

		return pointersPoolBuffer->mDeviceAddress + memoryOffset;
	}

	DeviceAddress FAssetManager::GetBoundsAddress() const
	{
		const Buffer* boundsPool = mGPU->AccessBuffer(mBoundsPool);
		TURBO_CHECK(boundsPool);

		return boundsPool->mDeviceAddress;
	}

	void FAssetManager::UnloadMesh(THandle<FMesh> meshHandle)
	{
		const FMesh* mesh = mMeshPool.Get(meshHandle);
		if (mesh == nullptr)
		{
			return;
		}

		const std::array buffersToDestroy = {
			mesh->mIndexBuffer,
			mesh->mPositionBuffer,
			mesh->mNormalBuffer,
			mesh->mTangentBuffer,
			mesh->mUVBuffer,
			mesh->mColorBuffer,
		};

		for (const THandle<Buffer>& bufferHandle : buffersToDestroy)
		{
			if (bufferHandle.IsValid())
			{
				mGPU->DestroyBuffer(bufferHandle);
			}
		}

#if RAY_TRACING_ENABLED
		mGPU->DestroyBLAS(mesh->mBlas);
#endif // RAY_TRACING_ENABLED

		mAssetCache.erase(mesh->mAssetHash);
		mMeshPool.Release(meshHandle);
	}

	THandle<Texture> FAssetManager::LoadTexture(FName path, const FTextureLoadingSettings& loadingSettings)
	{
		THandle<Texture> result = {};
		FAssetHash assetHash = 0;
		CoreUtils::HashCombine(assetHash, path, loadingSettings.mbSRGB);

		if (THandle<Texture> cachedAsset = FindCachedAsset<Texture>(assetHash))
		{
			return cachedAsset;
		}

		const std::filesystem::path fsPath{path.ToString()};
		if (fsPath.extension() == ".dds")
		{
			result = LoadDDS(path, loadingSettings);
		}

		if (result)
		{
			FTextureAsset& textureAsset = mTexturePool.Access(result);
			textureAsset.mAssetHash = assetHash;

			mAssetCache[assetHash] = result;

			if (loadingSettings.mOwner != nullptr)
			{
				loadingSettings.mOwner->mLoadedTextures.Push(result);
			}
		}

		return result.IsValid() ? result : EngineResources::GetPlaceholderTexture();
	}

	void FAssetManager::UnloadTexture(THandle<Texture> handle)
	{
		TURBO_CHECK(handle)

		const Texture* texture = mGPU->AccessTexture(handle);

		if (texture == nullptr)
		{
			return;
		}

		mAssetCache.erase(mTexturePool.Access(handle).mAssetHash);
		mGPU->DestroyTexture(handle);
	}

	THandle<Texture> FAssetManager::LoadDDS(FName path, const FTextureLoadingSettings& loadingSettings)
	{
		TRACE_ZONE_SCOPED()

		THandle<Texture> result = {};
		TURBO_LOG(LogTextureLoading, Info, "Loading {} loader.", path.ToString());

		std::vector<ByteType> meshBytes;
		if (FileSystem::LoadAssetData(path, meshBytes) == false)
		{
			TURBO_LOG(LogTextureLoading, Error, "Cannot load {} file.", path.ToString());
			return result;
		}

		dds::Image image;
		if (const dds::ReadResult readResult = dds::readImage(reinterpret_cast<u8*>(meshBytes.data()), meshBytes.size(), &image);
			readResult != dds::ReadResult::Success)
		{
			TURBO_LOG(LogTextureLoading, Error, "Error {} during loading {}", magic_enum::enum_name(readResult), path.ToString());
			return result;
		}

		VkFormat imageFormat = static_cast<VkFormat>(dds::getVulkanFormat(image.format, image.supportsAlpha));

		if (loadingSettings.mbSRGB)
		{
			switch (imageFormat)
			{
			case VK_FORMAT_BC1_RGB_UNORM_BLOCK:
				imageFormat = VK_FORMAT_BC1_RGB_SRGB_BLOCK;
				break;
			case VK_FORMAT_BC1_RGBA_UNORM_BLOCK:
   			imageFormat = VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
				break;

			case VK_FORMAT_BC2_UNORM_BLOCK:
				imageFormat = VK_FORMAT_BC2_SRGB_BLOCK;
				break;

			case VK_FORMAT_BC3_UNORM_BLOCK:
				imageFormat = VK_FORMAT_BC3_SRGB_BLOCK;
				break;

			default:
				// If format doesn't have srgb alternative, just skip it.
			}
		}

		ETextureType textureType;

		switch (image.dimension)
		{
		case dds::Texture1D:
			textureType = ETextureType::Texture1D;
			break;
		case dds::Texture2D:
			textureType = ETextureType::Texture2D;
			break;
		case dds::Texture3D:
			textureType = ETextureType::Texture3D;
			break;

		case dds::Unknown:
		case dds::Buffer:
		InvalidDefaultCase;
		}

		result = mGPU->CreateTexture({
		   .mWidth = SafeTrunc<u16>(image.width),
			.mHeight = SafeTrunc<u16>(image.height),
			.mDepth = SafeTrunc<u16>(image.depth),
			.mNumMips = SafeTrunc<u8>(image.numMips),
			.mFlags = ETextureFlags::SampledImage,
			.mFormat = imageFormat,
			.mType = textureType,
		});

		// Calculate all mips size
		u32 numDataBytes = 0;
		for (const dds::span<u8>& mipMap : image.mipmaps)
		{
			numDataBytes += mipMap.size_bytes();
		}

		// Create staging buffer
		const BufferBuilder stagingBufferBuilder = BufferBuilder::CreateStagingBuffer(numDataBytes);

		const THandle<Buffer> stagingBuffer = mGPU->CreateBuffer(stagingBufferBuilder);
		void* stagingMappedAddress = mGPU->AccessBuffer(stagingBuffer)->mMappedAddress;

		// Copy data to buffer;
		u32 dataOffset = 0;
		for (const dds::span<u8>& mipMap : image.mipmaps)
		{
			ByteType* mipDataStart = static_cast<ByteType*>(stagingMappedAddress) + dataOffset;
			std::memcpy(mipDataStart, mipMap.data(), mipMap.size_bytes());

			dataOffset += mipMap.size_bytes();
		}

		// copy buffer to image
		mGPU->ImmediateSubmit(FOnImmediateSubmit::CreateLambda(
				[&](CommandBuffer& cmd)
				{
					cmd.TransitionTexture(result, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);

					u32 bufferOffset = 0;
					for (u32 mipIndex = 0; mipIndex < image.numMips; ++mipIndex)
					{
						cmd.CopyBufferToTexture(stagingBuffer, result, mipIndex, bufferOffset);

						const u32 numMipBytes = image.mipmaps[mipIndex].size_bytes();
						bufferOffset += numMipBytes;
					}

					cmd.TransitionTexture(result, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
				})
		);

		mGPU->DestroyBuffer(stagingBuffer);

		return result;
	}
} // Turbo
