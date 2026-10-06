#pragma once

#include "RenderGraph/RenderGraph.h"

namespace Turbo
{
	class CommandBuffer;

	class FGeometryBuffer
	{
	public:
		static constexpr VkFormat kColorFormat = VK_FORMAT_B10G11R11_UFLOAT_PACK32;
		static constexpr VkFormat kDepthStencilFormat = VK_FORMAT_D32_SFLOAT;
		static constexpr VkFormat kAfterToneMapFormat = VK_FORMAT_R8G8B8A8_UNORM;

	public:
		void Init(RenderGraph* renderGraph, glm::ivec2 resolution);
		void BlitToPresent(RenderGraph* renderGraph, FRGResourceHandle presentTexture) const;

	public:
		FRGResourceHandle mDepthStencil = {};
		FRGResourceHandle mSceneColor = {};
		FRGResourceHandle mAfterToneMap = {};
	};
} // Turbo
