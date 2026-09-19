#include "Graphics/FrameGraph/RenderGraphUtils.h"

#include "Graphics/GPUDevice.h"

namespace Turbo
{
	void RenderGraphUtils::AddClearTexturePass(RenderGraph* renderGraph, FRGResourceHandle texture, glm::float4 color)
	{
		const FName passName(fmt::format("Clear {} to {}", renderGraph->GetTextureInfo(texture).mName, color));
		FRGPassInitializer pass = renderGraph->AddPass(passName, EPassType::Transfer);
		pass->WriteTexture(texture);

		pass->mExecutePass.BindLambda(
			[texture, color](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
			{
				cmd.ClearImage({
					.textureHandle = resources.GetTexture(texture),
					.color = color,
					.layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
				});
			}
		);
	}

	void RenderGraphUtils::AddBlitTexturePass(RenderGraph* renderGraph, FRGResourceHandle srcTexture, FRGResourceHandle dstTexture)
	{
		TURBO_CHECK(srcTexture != dstTexture)

		const FName passName(fmt::format(
			"Blit {} to {}",
			renderGraph->GetTextureInfo(srcTexture).mName,
			renderGraph->GetTextureInfo(dstTexture).mName)
		);

		FRGPassInitializer pass = renderGraph->AddPass(passName, EPassType::Transfer);
		pass->ReadTexture(srcTexture);
		pass->WriteTexture(dstTexture);

		pass->mExecutePass.BindLambda(
			[srcTexture, dstTexture](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
			{
				const THandle<Texture> srcHandle = resources.GetTexture(srcTexture);
				const THandle<Texture> dstHandle = resources.GetTexture(dstTexture);

				const Texture* colorTex = gpu->AccessTexture(srcHandle);
				const Texture* presentTex = gpu->AccessTexture(dstHandle);

				const FRect2DInt srcRect = FRect2DInt::FromSize(colorTex->GetSize2D());
				const FRect2DInt dstRect = FRect2DInt::FromSize(presentTex->GetSize2D());

				cmd.BlitImage({
					.src = srcHandle,
					.srcRect = srcRect,
					.dst = dstHandle,
					.dstRect = dstRect,
				});
			}
		);
	}

	void RenderGraphUtils::AddFillBufferPass(
		RenderGraph* renderGraph,
		FRGResourceHandle srcBuffer,
		DeviceSize offset,
		DeviceSize size,
		u32 value
	)
	{
		const FName passName(fmt::format(
			"Fill {} (0x{:x}->0x{:x}) with 0x{:x}",
			renderGraph->GetBufferInfo(srcBuffer).mName,
			offset,
			size,
			value
		));

		FRGPassInitializer pass = renderGraph->AddPass(passName, EPassType::Transfer);
		pass->WriteBuffer(srcBuffer);

		pass->mExecutePass.BindLambda(
			[=](GPUDevice* gpu, CommandBuffer& cmd, FRenderResources& resources)
			{
				const THandle<Buffer> srcHandle = resources.GetBuffer(srcBuffer);
				cmd.FillBuffer(srcHandle, offset, size, value);
			}
		);
	}
} // Turbo
