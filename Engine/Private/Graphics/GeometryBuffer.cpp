#include "Graphics/GeometryBuffer.h"

#include "Graphics/Enums.h"
#include "Graphics/RenderGraph//RenderGraphUtils.h"

namespace Turbo
{
	void FGeometryBuffer::Init(RenderGraph* renderGraph, glm::ivec2 resolution)
	{
		const static FName geometryBufferColorName = FName{"GBuffer_Color"};
		const static FName geometryBufferDepthName = FName{"GBuffer_Depth"};
		const static FName geometryBufferAfterToneMapName = FName{"GBuffer_AfterToneMap"};

		const FRGTextureInfo colorInfo = {
			.mWidth = static_cast<u16>(resolution.x),
			.mHeight = static_cast<u16>(resolution.y),
			.mFormat = kColorFormat,
			.mFlags = ETextureFlags::RenderTarget | ETextureFlags::SampledImage,
			.mName = geometryBufferColorName
		};

		const FRGTextureInfo depthInfo = {
			.mWidth = static_cast<u16>(resolution.x),
			.mHeight = static_cast<u16>(resolution.y),
			.mFormat = kDepthStencilFormat,
			.mFlags = ETextureFlags::RenderTarget | ETextureFlags::SampledImage,
			.mName = geometryBufferDepthName
		};

		const FRGTextureInfo afterToneMap = {
			.mWidth = static_cast<u16>(resolution.x),
			.mHeight = static_cast<u16>(resolution.y),
			.mFormat = kAfterToneMapFormat,
			.mFlags = ETextureFlags::StorageImage | ETextureFlags::SampledImage,
			.mName = geometryBufferAfterToneMapName
		};

		mSceneColor = renderGraph->CreateTexture(colorInfo);
		mDepthStencil = renderGraph->CreateTexture(depthInfo);
		mAfterToneMap = renderGraph->CreateTexture(afterToneMap);
	}

	void FGeometryBuffer::BlitToPresent(RenderGraph* graphBuilder, FRGResourceHandle presentTexture) const
	{
		RenderGraphUtils::AddBlitTexturePass(graphBuilder, mAfterToneMap, presentTexture);
	}
} // Turbo
