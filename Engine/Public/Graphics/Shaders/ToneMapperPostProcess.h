#pragma once

#include "Core/DataStructures/Handle.h"
#include "Graphics/RenderGraph/RenderGraph.h"
#include "Graphics/GPUDevice.h"
#include "Graphics/Resources.h"

namespace Turbo::ToneMapperPostProcess
{
	struct FUniformBuffer
	{
   	fp32 mExposure;
      fp32 mOneOverPreExposure;

		fp32 mSaturation;

		glm::float3 mOffset;
		glm::float3 mSlope;
		glm::float3 mPower;
	};

	struct FPushConstants
	{
		u32 mSceneColor = kInvalidBinding;
		u32 mOutput = kInvalidBinding;
		glm::uint2 mTextureSize = {};

		DeviceAddress mUniforms = kNullDeviceAddress;
	};

	inline THandle<Pipeline> CreatePipeline(GPUDevice* gpu)
	{
		return gpu->CreatePipeline({
			.mShaderStateBuilder = {{FName("PostProcess/ToneMapperPostProcess"), VK_SHADER_STAGE_COMPUTE_BIT}},
			.mPushConstantSize = sizeof(FPushConstants),
			.mName = FName("ToneMapperPostProcess"),
		});
	}
} // namespace Turbo::ToneMapperPostProcess
