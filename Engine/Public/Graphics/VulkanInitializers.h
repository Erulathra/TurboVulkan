#pragma once

#include "Graphics/GraphicsCore.h"

namespace Turbo {
	namespace VkInit
	{
		VkCommandPoolCreateInfo CommandPoolCreateInfo(u32 queueFamilyIndex, VkCommandPoolCreateFlags flags = 0);
		VkCommandBufferAllocateInfo CommandBufferAllocateInfo(VkCommandPool vkCommandPool);

		VkFenceCreateInfo FenceCreateInfo(VkFenceCreateFlags flags = 0);
		VkSemaphoreCreateInfo SemaphoreCreateInfo(VkSemaphoreCreateFlags flags = 0);

		VkImageSubresourceRange ImageSubresourceRange(VkImageAspectFlags aspectMask = VK_IMAGE_ASPECT_COLOR_BIT);

		VkSemaphoreSubmitInfo SemaphoreSubmitInfo(VkSemaphore signalSemaphore, VkPipelineStageFlags2 stageMask);
		VkCommandBufferSubmitInfo CommandBufferSubmitInfo(VkCommandBuffer commandBuffer);
		VkSubmitInfo2 SubmitInfo(const VkCommandBufferSubmitInfo& commandBuffer, const VkSemaphoreSubmitInfo* signalSemaphore, const VkSemaphoreSubmitInfo* waitSemaphore);

		VkPresentInfoKHR PresentInfo(const VkSwapchainKHR& swapChain, const VkSemaphore& waitSemaphore, const u32& imageIndex);
	};
} // Turbo
