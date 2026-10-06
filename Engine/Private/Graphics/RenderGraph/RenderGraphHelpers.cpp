#include "Graphics/GPUDevice.h"
#include "Graphics/VulkanHelpers.h"
#include "Graphics/VulkanInitializers.h"
#include "Graphics/RenderGraph//RenderGraph.h"

namespace Turbo
{
	VkImageSubresourceRange FindSubresourceRange(VkFormat format)
	{
		VkImageAspectFlags aspectFlags = {};

		if (TextureFormat::HasDepth(format))
		{
			aspectFlags |= VK_IMAGE_ASPECT_DEPTH_BIT;

			if (TextureFormat::HasStencil(format))
			{
				aspectFlags |= VK_IMAGE_ASPECT_STENCIL_BIT;
			}
		}
		else
		{
			aspectFlags |= VK_IMAGE_ASPECT_COLOR_BIT;
		}

		return VkInit::ImageSubresourceRange(aspectFlags);
	}

	bool FRGTextureInfo::IsValid() const
	{
		return mWidth * mHeight > 1
			&& mFormat != VK_FORMAT_UNDEFINED
			&& mName.IsNone() == false;
	}

	bool FRGBufferInfo::IsValid() const
	{
		return mBufferFlags != EBufferFlags::None
			&& mSize > 0;
	}

	VkBufferMemoryBarrier2 FRGBufferMemoryBarrier::ToVkBufferBarrier(GPUDevice* gpu, THandle<Buffer> bufferHandle) const
	{
		VkBufferMemoryBarrier2 vkBarrier = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER_2,
			.pNext = nullptr,
		};
		vkBarrier.srcStageMask = mSrcStageMask;
		vkBarrier.srcAccessMask = mSrcAccessMask;
		vkBarrier.dstStageMask = mDstStageMask;
		vkBarrier.dstAccessMask = mDstAccessMask;
		vkBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		vkBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;

		const Buffer* buffer = gpu->AccessBuffer(bufferHandle);
		vkBarrier.buffer = buffer->mVkBuffer;
		vkBarrier.offset = 0;
		vkBarrier.size = VK_WHOLE_SIZE;

		return vkBarrier;
	}

	VkImageMemoryBarrier2 FRGTextureMemoryBarrier::ToVkImageBarrier(GPUDevice* gpu, THandle<Texture> textureHandle) const
	{
		VkImageMemoryBarrier2 vkBarrier = {
		   .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
			.pNext = nullptr,
		};
		vkBarrier.srcStageMask = mSrcStageMask;
		vkBarrier.srcAccessMask = mSrcAccessMask;
		vkBarrier.dstStageMask = mDstStageMask;
		vkBarrier.dstAccessMask = mDstAccessMask;
		vkBarrier.oldLayout = ToVkImageLayout(mOldLayout);
		vkBarrier.newLayout = ToVkImageLayout(mNewLayout);
		vkBarrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
		vkBarrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;

		const Texture* texture = gpu->AccessTexture(textureHandle);
		TURBO_CHECK(texture)

		vkBarrier.image = texture->mVkImage;
		vkBarrier.subresourceRange = FindSubresourceRange(texture->mFormat);

		return vkBarrier;
	}
}
