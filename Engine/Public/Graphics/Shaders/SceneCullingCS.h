#pragma once

#include "Core/DataStructures/Handle.h"
#include "Graphics/GPUDevice.h"
#include "Graphics/Resources.h"

namespace Turbo::SceneCullingCS
{
	struct FPushConstants
	{
		DeviceAddress mViewData;
		DeviceAddress mDrawData;
		DeviceAddress mBounds;

		DeviceAddress mDrawIndirectCommand;

		u32 mNumDraws;
	};

	inline THandle<Pipeline> CreatePipeline(GPUDevice* gpu)
	{
		return gpu->CreatePipeline({
			.mShaderStateBuilder = {{FName("SceneRendering/SceneCulling"), VK_SHADER_STAGE_COMPUTE_BIT}},
			.mPushConstantSize = sizeof(FPushConstants),
			.mName = FName("SceneCulling"),
		});
	}
}
