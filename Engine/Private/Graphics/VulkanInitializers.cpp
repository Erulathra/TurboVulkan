#include "Graphics/VulkanInitializers.h"
#include "Graphics/VulkanHelpers.h"

namespace Turbo {
	VkCommandPoolCreateInfo VkInit::CommandPoolCreateInfo(u32 queueFamilyIndex, VkCommandPoolCreateFlags flags)
	{
		return {
		   .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
			.flags = flags,
			.queueFamilyIndex = queueFamilyIndex,
		};
	}

	VkCommandBufferAllocateInfo VkInit::CommandBufferAllocateInfo(VkCommandPool vkCommandPool)
	{
		return {
		   .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			.commandPool = vkCommandPool,
			.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			.commandBufferCount = 1,
		};
	}

	VkFenceCreateInfo VkInit::FenceCreateInfo(VkFenceCreateFlags flags)
	{
		return {
   		.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
   		.flags = flags,
		};
	}

	VkSemaphoreCreateInfo VkInit::SemaphoreCreateInfo(VkSemaphoreCreateFlags flags)
	{
		return {
   		.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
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
			.semaphore = signalSemaphore,
			.value = 1,
			.stageMask = stageMask,
			.deviceIndex = 0,
		};
	}

	VkCommandBufferSubmitInfo VkInit::CommandBufferSubmitInfo(VkCommandBuffer commandBuffer)
	{
		return {
   		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO,
   		.commandBuffer = commandBuffer,
     		.deviceMask = 0,
		};
	}

	VkSubmitInfo2 VkInit::SubmitInfo(const VkCommandBufferSubmitInfo& commandBuffer, const VkSemaphoreSubmitInfo* signalSemaphore, const VkSemaphoreSubmitInfo* waitSemaphore)
	{
		return {
			.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2,
			.waitSemaphoreInfoCount = waitSemaphore == nullptr ? 0u : 1u,
			.pWaitSemaphoreInfos = waitSemaphore,
			.commandBufferInfoCount = 1,
			.pCommandBufferInfos = &commandBuffer,
			.signalSemaphoreInfoCount = signalSemaphore == nullptr ? 0u : 1u,
			.pSignalSemaphoreInfos = signalSemaphore,
		};
	}
} // Turbo
