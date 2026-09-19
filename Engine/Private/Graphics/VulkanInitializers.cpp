#include "Graphics/VulkanInitializers.h"
#include "Graphics/VulkanHelpers.h"

namespace Turbo {
	VkCommandPoolCreateInfo VkInit::CommandPoolCreateInfo(u32 queueFamilyIndex, VkCommandPoolCreateFlags flags)
	{
		return {
		   .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
			.pNext = nullptr,
			.flags = flags,
			.queueFamilyIndex = queueFamilyIndex,
		};
	}

	VkCommandBufferAllocateInfo VkInit::CommandBufferAllocateInfo(VkCommandPool vkCommandPool)
	{
		return {
		   .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			.pNext = nullptr,
			.commandPool = vkCommandPool,
			.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			.commandBufferCount = 1,
		};
	}

	VkFenceCreateInfo VkInit::FenceCreateInfo(VkFenceCreateFlags flags)
	{
		return {
   		.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
   		.pNext = nullptr,
   		.flags = flags,
		};
	}

	VkSemaphoreCreateInfo VkInit::SemaphoreCreateInfo(VkSemaphoreCreateFlags flags)
	{
		return {
   		.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
   		.pNext = nullptr,
   		.flags = flags,
		};
	}

	VkImageSubresourceRange VkInit::ImageSubresourceRange(VkImageAspectFlags aspectMask)
	{
		return {
   		.aspectMask = aspectMask,
   		.levelCount = VK_REMAINING_MIP_LEVELS,
   		.layerCount = VK_REMAINING_ARRAY_LAYERS,
		};
	}

	VkSemaphoreSubmitInfo VkInit::SemaphoreSubmitInfo(VkSemaphore signalSemaphore, VkPipelineStageFlags2 stageMask)
	{
		return {
			.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO,
			.pNext = nullptr,
			.semaphore = signalSemaphore,
			.stageMask = stageMask,
		};
	}

	VkCommandBufferSubmitInfo VkInit::CommandBufferSubmitInfo(VkCommandBuffer commandBuffer)
	{
		return {
   		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
   		.pNext = nullptr,
   		.deviceMask = 0,
		};
	}

	VkSubmitInfo2 VkInit::SubmitInfo(const VkCommandBufferSubmitInfo& commandBuffer, const VkSemaphoreSubmitInfo* signalSemaphore, const VkSemaphoreSubmitInfo* waitSemaphore)
	{
	   const u32 signalSemaphoreCount = signalSemaphore ? 1 : 0;
	   const u32 waitSemaphoreCount = waitSemaphore ? 1 : 0;

		return {
			.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
			.pNext = nullptr,
			.waitSemaphoreInfoCount = waitSemaphoreCount,
			.pWaitSemaphoreInfos = waitSemaphore,
			.commandBufferInfoCount = 0,
			.pCommandBufferInfos = &commandBuffer,
			.signalSemaphoreInfoCount = signalSemaphoreCount,
			.pSignalSemaphoreInfos = signalSemaphore,
		};
	}
} // Turbo
