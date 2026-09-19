#pragma once

#include "Graphics/GPUDevice.h"

namespace Turbo
{
	struct FMaterial;
	struct FMesh;
	struct Engine;

	namespace EngineMaterials
	{
		inline const FName kTriangleTest = FName("MeshTriangleTest");
		inline const FName kOpaqueBasePass = FName("OpaqueBasePass");

		void InitEngineMaterials(GPUDevice* gpu);

		struct FBasePassMaterialData
		{
			u32 mBaseColorSampler = kInvalidBinding;
			u32 mMetalicRoughnessSampler = kInvalidBinding;
			u32 mNormalSampler = kInvalidBinding;
		};

		struct FBasePassInstanceData
		{
			u32 mBaseColorTexture = kInvalidBinding;
			u32 mMetalicRoughnessTexture = kInvalidBinding;
			u32 mNormalTexture = kInvalidBinding;

			fp32 mNormalScale = 1.f;
			glm::float4 mBaseColorFactor = glm::float4(1.f);
			fp32 mMetalicFactor = 0.f;
			fp32 mRoughnessFactor = 1.f;
		};
	}

	namespace EngineResources
	{
	   // TODO(SS) Remove global variables
		void InitEngineSamplers(GPUDevice* gpu);
		void InitEngineTextures(GPUDevice* gpu);
		void LoadPlaceholders();

		void DestroyEngineResources(GPUDevice* gpu);

		THandle<Sampler> GetDefaultLinearSampler();
		THandle<Sampler> GetDefaultNearestNeighbourSampler();

		THandle<Texture> GetWhiteTexture();
		THandle<Texture> GetBlackTexture();
		THandle<Texture> GetPlaceholderTexture();
		THandle<Texture> GetORMPlaceholderTexture();
		THandle<Texture> GetFlatNormalMapTexture();

		THandle<FMesh> GetPlaceholderMesh();

		void GenerateCheckerboardTextureData(
			ByteType* outBytes,
			glm::uint2 size,
			std::span<const ByteType> onValue,
			std::span<const ByteType> offValue
		);
	}
}
