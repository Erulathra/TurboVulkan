#include "Graphics/Debug.h"

#include "Core/Utils/StringUtils.h"
#include "Debug/RenderDocFrameDebuggerAPI.h"
#include "Graphics/CommandBuffer.h"
#include "Graphics/GPUDevice.h"
#include "Graphics/FrameGraph/RenderGraph.h"

namespace Turbo
{
#if WITH_DEBUG_RENDERING_FEATURES
	FScopedLabelRegion::FScopedLabelRegion(CommandBuffer& commandBuffer, const char* label, glm::float4 color)
		: mCommandBuffer(&commandBuffer)
	{
		TURBO_CHECK(mCommandBuffer && mCommandBuffer->mGpu)
		commandBuffer.BeginDebugUtilsLabel(label, color);

#if WITH_PROFILER
		mGPUZone = new tracy::VkCtxScope(
			commandBuffer.mGpu->mTraceGpuCtx,
			0,
			StringUtils::kEmptyCString, 0,
			StringUtils::kEmptyCString, 0,
			label, std::strlen(label),
			commandBuffer.mVkCommandBuffer,
			true
		);

		mCPUZone = new tracy::ScopedZone(
			0,
			StringUtils::kEmptyCString, 0,
			StringUtils::kEmptyCString, 0,
			label, std::strlen(label),
			TRACY_CALLSTACK,
			true
			);
#endif // WITH_PROFILER
	}

	FScopedLabelRegion::~FScopedLabelRegion()
	{
		TURBO_CHECK(mCommandBuffer)
		mCommandBuffer->EndDebugUtilsLabel();

		delete mGPUZone;
		delete mCPUZone;
	}

#endif // WITH_DEBUG_RENDERING_FEATURES

	void IFrameDebuggerAPI::Emplace()
	{
		IFrameDebuggerAPI& renderDoc = entt::locator<IFrameDebuggerAPI>::emplace<FRenderDocFrameDebuggerAPI>();
		if (renderDoc.Init() == false)
		{
			entt::locator<IFrameDebuggerAPI>::emplace<FNullFrameDebuggerAPI>();
		}
	}

	FScopedRenderCapture::FScopedRenderCapture(bool bCapture, RenderGraph& graphBuilder)
	{
		if (bCapture)
		{
			mGraphBuilder = &graphBuilder;

			static FName passName = FName("BeginRenderCapture");
			auto pass = graphBuilder.AddPass(passName, EPassType::Compute);
			pass->mExecutePass.BindLambda(
				[](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
				{
					entt::locator<IFrameDebuggerAPI>::value().BeginCapture(gpu, nullptr);
				}
			);
		}
	}

	FScopedRenderCapture::~FScopedRenderCapture()
	{
		if (mGraphBuilder)
		{
			static FName passName = FName("EndRenderCapture");
			FRGPassInitializer pass = mGraphBuilder->AddPass(passName, EPassType::Compute);
			pass->mExecutePass.BindLambda(
				[](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
				{
					entt::locator<IFrameDebuggerAPI>::value().EndCapture(gpu, nullptr);
				}
			);
		}
	}
} // Turbo
