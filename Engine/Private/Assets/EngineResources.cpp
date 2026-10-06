#include "Assets/EngineResources.h"

#include "Assets/AssetManager.h"
#include "Assets/MaterialManager.h"
#include "Graphics/GPUDevice.h"

namespace Turbo
{
	namespace
	{
		THandle<Sampler> gDefaultLinearSampler;
		THandle<Sampler> gDefaultNearestNeighbourSampler;

		THandle<Texture> gWhiteTexture;
		THandle<Texture> gBlackTexture;
		THandle<Texture> gPlaceholderTexture;
		THandle<Texture> gORMPlaceholderTexture;
		THandle<Texture> gFlatNormalMapTexture;

		THandle<FMesh> gPlaceholderMesh;
	}

	namespace EngineMaterials
	{
		void InitEngineMaterials(GPUDevice* gpu)
		{
			FMaterialManager& materialManager = entt::locator<FMaterialManager>::value();
			PipelineBuilder graphicsPipelineBuilder = FMaterialManager::CreateOpaquePipeline("OpaqueBasePass.slang");

			PipelineBuilder depthPipelineBuilder = FMaterialManager::CreateDepthPrepassPipeline("DepthPrepass.slang");
			const THandle<FMaterial> basePassMat = materialManager.CreateMaterial(FMaterialBuilder{
				.mGraphicsPipeline = &graphicsPipelineBuilder,
				.mDepthOnlyPipeline = &depthPipelineBuilder,
				.mMaxInstances = 2048,
				.mMaterialDataSize = sizeof(FBasePassMaterialData),
				.mPerInstanceDataSize = sizeof(FBasePassInstanceData),
				.mName = kOpaqueBasePass
			});

			gpu->ImmediateSubmit([&](CommandBuffer* cmd)
			{
				FBasePassMaterialData matData;
				matData.mBaseColorSampler = gDefaultLinearSampler.GetIndex();
				matData.mMetalicRoughnessSampler = gDefaultLinearSampler.GetIndex();
				matData.mNormalSampler = gDefaultLinearSampler.GetIndex();

				materialManager.UpdateMaterialData(cmd, basePassMat, MakeDataView(&matData));
			});
		}

	}

	namespace EngineResources
	{
		void InitEngineSamplers(GPUDevice* gpu)
		{
			gDefaultLinearSampler = gpu->CreateSampler({
   			.mMinFilter = EFilter::Nearest,
   			.mMagFilter = EFilter::Linear,
   			.mMipFilter = EMipFilter::Linear,
   			.mName = FName("DefaultLinear")}
			);

			gDefaultNearestNeighbourSampler = gpu->CreateSampler({
      		.mMinFilter = EFilter::Nearest,
      		.mMagFilter = EFilter::Nearest,
      		.mMipFilter = EMipFilter::Linear,
            .mAddressMode = ESamplerAddressMode::ClampToEdge,
      		.mName = FName("NearestNeighbour")
			});
		}

		void InitEngineTextures(GPUDevice* gpu)
		{
			TextureBuilder textureBuilder = {
   			.mFlags = ETextureFlags::SampledImage,
			   .mFormat = VK_FORMAT_R8G8B8A8_UNORM,
				.mType = ETextureType::Texture2D,
			};

			textureBuilder.mName = FName("Engine::White");
			gWhiteTexture = gpu->CreateTexture(textureBuilder);
			constexpr u8 whiteBytes[]{0xff, 0xff, 0xff, 0xff};
			gpu->UploadTextureUsingStagingBuffer(gWhiteTexture, MakeView(whiteBytes, ArrayLen(whiteBytes)));

			textureBuilder.mName = FName("Engine::Black");
			gBlackTexture = gpu->CreateTexture(textureBuilder);
			constexpr u8 blackBytes[]{0x0, 0x0, 0x0, 0xff};
			gpu->UploadTextureUsingStagingBuffer(gBlackTexture, MakeView(blackBytes, ArrayLen(blackBytes)));

			textureBuilder.mName = FName("Engine::ORMPlaceholder");
			gORMPlaceholderTexture = gpu->CreateTexture(textureBuilder);
			constexpr u8 ormBytes[]{0xFF, 0xFF, 0xFF, 0xFF};
			gpu->UploadTextureUsingStagingBuffer(gORMPlaceholderTexture, MakeView(ormBytes, ArrayLen(ormBytes)));

			textureBuilder.mName = FName("Engine::FlatNormalMap");
			gFlatNormalMapTexture = gpu->CreateTexture(textureBuilder);
			constexpr u8 flatNormalBytes[]{0x80, 0x80, 0xFF, 0xFF};
			gpu->UploadTextureUsingStagingBuffer(gFlatNormalMapTexture, MakeView(flatNormalBytes, ArrayLen(flatNormalBytes)));
		}

		void LoadPlaceholders()
		{
			FAssetManager& assetManager = entt::locator<FAssetManager>::value();
			gPlaceholderTexture = assetManager.LoadTexture(FName("Content/Engine/T_Placeholder.dds"), {true});
		}

		void DestroyEngineResources(GPUDevice* gpu)
		{
			gpu->DestroySampler(gDefaultLinearSampler);
			gpu->DestroySampler(gDefaultNearestNeighbourSampler);

			gpu->DestroyTexture(gWhiteTexture);
			gpu->DestroyTexture(gBlackTexture);
			gpu->DestroyTexture(gPlaceholderTexture);
			gpu->DestroyTexture(gORMPlaceholderTexture);
			gpu->DestroyTexture(gFlatNormalMapTexture);

			FAssetManager& assetManager = entt::locator<FAssetManager>::value();
			// assetManager.UnloadMesh(gPlaceholderMesh);
		}

		THandle<Sampler> GetDefaultLinearSampler()
		{
			return gDefaultLinearSampler;
		}

		THandle<Sampler> GetDefaultNearestNeighbourSampler()
		{
			return gDefaultNearestNeighbourSampler;
		}

		THandle<Texture> GetWhiteTexture()
		{
			return gWhiteTexture;
		}

		THandle<Texture> GetBlackTexture()
		{
			return gBlackTexture;
		}

		THandle<Texture> GetPlaceholderTexture()
		{
			return gPlaceholderTexture;
		}

		THandle<Texture> GetORMPlaceholderTexture()
		{
			return gORMPlaceholderTexture;
		}

		THandle<Texture> GetFlatNormalMapTexture()
		{
			return gFlatNormalMapTexture;
		}

		THandle<FMesh> GetPlaceholderMesh()
		{
			return gPlaceholderMesh;
		}

		void GenerateCheckerboardTextureData(ByteType* outBytes, glm::uint2 size, std::span<const ByteType> onValue, std::span<const ByteType> offValue)
		{
			const u32 bytesPerPixel = onValue.size();
			const glm::uint2 halfSize = size / glm::uint2(2, 2);
			TURBO_CHECK(onValue.size() == offValue.size())

			for (u32 y = 0; y < size.y; ++y)
			{
				for (u32 x = 0; x < size.x; ++x)
				{
					const u32 byteIndex = (y * size.x + x) * bytesPerPixel;
					for (u32 pixelByteOffset = 0; pixelByteOffset < bytesPerPixel; ++pixelByteOffset)
					{
						ByteType& targetByte = *(outBytes + byteIndex + pixelByteOffset);
						const bool bPixelOn = x > halfSize.x ^ y > halfSize.y;
						targetByte = bPixelOn ? onValue[pixelByteOffset] : offValue[pixelByteOffset];
					}
				}
			}
		}
	}
}
