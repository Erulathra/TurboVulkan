#include "Graphics/CommandBuffer.h"

#include "CommonMacros.h"
#include "Core/DataStructures/Handle.h"
#include "Core/Engine.h"
#include "Graphics/GPUDevice.h"
#include "Graphics/Resources.h"
#include "Graphics/VulkanInitializers.h"

namespace Turbo
{
	void CommandBuffer::Begin()
	{
		mbRecording = true;
		VkCommandBufferBeginInfo beginInfo = {};
		beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
		beginInfo.pNext = nullptr;

		beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

		CHECK_VULKAN(vkBeginCommandBuffer(mVkCommandBuffer, &beginInfo));
	}

	void CommandBuffer::End()
	{
	   CHECK_VULKAN(vkEndCommandBuffer(mVkCommandBuffer));
	}

	RenderingAttachments& RenderingAttachments::Reset()
	{
		mNumColorAttachments = 0;
		mDepthAttachment = {};

		return *this;
	}

	void CommandBuffer::ClearImage(const ClearImageParams& params)
	{
		Texture* texture = mGpu->AccessTexture(params.textureHandle);
		TURBO_CHECK(texture)

		const VkClearColorValue clearColorValue = {params.color.r, params.color.g, params.color.b, params.color.a};
		const VkImageSubresourceRange subresourceRange = VkInit::ImageSubresourceRange();

		vkCmdClearColorImage(mVkCommandBuffer, texture->mVkImage, params.layout, &clearColorValue, 1, &subresourceRange);
	}

	void CommandBuffer::BlitImage(const BlitImageParams& params)
	{
		VkImageBlit2 region = {};
		region.sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2;
		region.pNext = nullptr;

		region.srcOffsets[0] = VulkanConverters::ToOffset3D(glm::ivec3(params.srcRect.Position, 0.f));
		region.srcOffsets[1] = VulkanConverters::ToOffset3D(glm::ivec3(params.srcRect.Position + params.srcRect.Size, 1.f));

		region.dstOffsets[0] = VulkanConverters::ToOffset3D(glm::ivec3(params.dstRect.Position, 0.f));
		region.dstOffsets[1] = VulkanConverters::ToOffset3D(glm::ivec3(params.dstRect.Position + params.dstRect.Size, 1.f));

		VkImageSubresourceLayers layers = {};
		layers.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		layers.baseArrayLayer = 0;
		layers.layerCount = 1;
		layers.mipLevel = 0;

		region.srcSubresource = layers;
		region.dstSubresource = layers;

		VkBlitImageInfo2 blitInfo = {};
		blitInfo.sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2;
		blitInfo.pNext = nullptr;

		Texture* srcTexture = mGpu->AccessTexture(params.src);
		Texture* dstTexture = mGpu->AccessTexture(params.dst);
		TURBO_CHECK(srcTexture && dstTexture)

		blitInfo.srcImage = srcTexture->mVkImage;
		blitInfo.srcImageLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		blitInfo.dstImage = dstTexture->mVkImage;
		blitInfo.dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;

		blitInfo.filter = ToVkFilter(params.filter);
		blitInfo.regionCount = 1;
		blitInfo.pRegions = &region;

		vkCmdBlitImage2(mVkCommandBuffer, &blitInfo);
	}

	void CommandBuffer::CopyBuffer(THandle<Buffer> src, THandle<Buffer> dst, DeviceSize size)
	{
		const CopyBufferParams copyBufferInfo = {
			.mSrc = src,
			.mDst = dst,
			.mSize = size,
		};

		CopyBuffer(copyBufferInfo);
	}

	void CommandBuffer::CopyBuffer(const CopyBufferParams& params)
	{
		VkBufferCopy2 bufferCopy = {};
		bufferCopy.sType = VK_STRUCTURE_TYPE_BUFFER_COPY_2;
		bufferCopy.pNext = nullptr;

		bufferCopy.srcOffset = params.mSrcOffset;
		bufferCopy.dstOffset = params.mDstOffset;
		bufferCopy.size = params.mSize;

		TURBO_CHECK(bufferCopy.size > 0);

		const Buffer* srcBuffer = mGpu->AccessBuffer(params.mSrc);
		const Buffer* dstBuffer = mGpu->AccessBuffer(params.mDst);

		VkCopyBufferInfo2 copyBufferInfo;
		copyBufferInfo.sType = VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2;
		copyBufferInfo.pNext = nullptr;

		copyBufferInfo.srcBuffer = srcBuffer->mVkBuffer;
		copyBufferInfo.dstBuffer = dstBuffer->mVkBuffer;
		copyBufferInfo.regionCount = 1;
		copyBufferInfo.pRegions = &bufferCopy;

		vkCmdCopyBuffer2(mVkCommandBuffer, &copyBufferInfo);
	}

	void CommandBuffer::CopyBufferToTexture(THandle<Buffer> src, THandle<Texture> dst, u32 mipIndex, DeviceSize bufferOffset)
	{
		const Buffer* srcBuffer = mGpu->AccessBuffer(src);
		const Texture* dstTexture = mGpu->AccessTexture(dst);
		const glm::int2 texSize = dstTexture->GetSize2D();
		const glm::int2 mipSize = glm::int2(texSize.x >> mipIndex, texSize.y >> mipIndex);

		VkImageSubresourceLayers imageSubresource = {};
		imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		imageSubresource.mipLevel = mipIndex;
		imageSubresource.baseArrayLayer = 0;
		imageSubresource.layerCount = 1;

		VkBufferImageCopy2 bufferImageCopy = {};
		bufferImageCopy.sType = VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2;
		bufferImageCopy.pNext = nullptr;

		bufferImageCopy.bufferOffset = bufferOffset;
		bufferImageCopy.bufferRowLength = mipSize.x;
		bufferImageCopy.bufferImageHeight = mipSize.y;
		bufferImageCopy.imageOffset = VulkanConverters::ToOffset3D(glm::int3(0.f));
		bufferImageCopy.imageExtent = VulkanConverters::ToExtent3D(glm::int3(mipSize, 1.f));
		bufferImageCopy.imageSubresource = imageSubresource;

		VkCopyBufferToImageInfo2 copyBufferToImageInfo = {};
		copyBufferToImageInfo.sType = VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2;
		copyBufferToImageInfo.pNext = nullptr;

		copyBufferToImageInfo.srcBuffer = srcBuffer->mVkBuffer;
		copyBufferToImageInfo.dstImage = dstTexture->mVkImage;
		copyBufferToImageInfo.dstImageLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		copyBufferToImageInfo.regionCount = 1;
		copyBufferToImageInfo.pRegions = &bufferImageCopy;

		vkCmdCopyBufferToImage2(mVkCommandBuffer, &copyBufferToImageInfo);
	}

	void CommandBuffer::FillBuffer(THandle<Buffer> dst, DeviceSize offset, DeviceSize size, u32 value)
	{
		TURBO_CHECK(offset % 4 == 0 && size % 4 == 0)
		const Buffer* dstBuffer = mGpu->AccessBuffer(dst);

		vkCmdFillBuffer(mVkCommandBuffer, dstBuffer->mVkBuffer, offset, size, value);
	}

	void CommandBuffer::BindDescriptorSet(VkDescriptorSet vkDescriptorSet, u32 setIndex)
	{
		const Pipeline* currentPipeline = mGpu->AccessPipeline(mCurrentPipeline);

		vkCmdBindDescriptorSets(
			mVkCommandBuffer,
			currentPipeline->mVkBindPoint,
			currentPipeline->mVkLayout,
			setIndex,
			1,
			&vkDescriptorSet,
			0,
			nullptr
		);
	}

	void CommandBuffer::BindPipeline(THandle<Pipeline> pipelineHandle)
	{
		const Pipeline* pipeline = mGpu->AccessPipeline(pipelineHandle);
		TURBO_CHECK(pipeline)

		vkCmdBindPipeline(mVkCommandBuffer, pipeline->mVkBindPoint, pipeline->mVkPipeline);
		mCurrentPipeline = pipelineHandle;
	}

	void CommandBuffer::BindIndexBuffer(THandle<Buffer> indexBuffer)
	{
		const Buffer* buffer = mGpu->AccessBuffer(indexBuffer);
		TURBO_CHECK(buffer)

		vkCmdBindIndexBuffer(mVkCommandBuffer, buffer->mVkBuffer, 0, VK_INDEX_TYPE_UINT32);
	}

	void CommandBuffer::Dispatch(const glm::uint3& groupCount)
	{
   	vkCmdDispatch(mVkCommandBuffer, groupCount.x, groupCount.y, groupCount.z);
	}

	void CommandBuffer::BeginRendering(const RenderingAttachments& renderingAttachments)
	{
		VkRenderingInfo renderingInfo = {};
		renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		renderingInfo.pNext = nullptr;

		renderingInfo.layerCount = 1;

		VkRenderingAttachmentInfo colorAttachments[kMaxColorAttachments];
		VkRenderingAttachmentInfo vkDepthAttachmentInfo = {};

		glm::ivec2 attachmentSize;
		for (u32 attachmentIndex = 0; attachmentIndex < renderingAttachments.mNumColorAttachments; ++attachmentIndex)
		{
			const Attachment& attachment = renderingAttachments.mColorAttachments[attachmentIndex];

			const Texture* attachmentTexture = mGpu->AccessTexture(attachment.mTexture);
			TURBO_CHECK(attachmentTexture)

			TURBO_CHECK(attachmentIndex == 0 || attachmentSize == attachmentTexture->GetSize2D())
			attachmentSize = attachmentTexture->GetSize2D();

			VkRenderingAttachmentInfo& vkAttachmentInfo = colorAttachments[attachmentIndex];
			vkAttachmentInfo = {};
			vkAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			vkAttachmentInfo.pNext = nullptr;

			vkAttachmentInfo.imageView = attachmentTexture->mVkImageView;
			vkAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
			vkAttachmentInfo.loadOp = ToVkLoadOp(attachment.mLoadOp);
			vkAttachmentInfo.storeOp = ToVkStoreOp(attachment.mStoreOp);
			vkAttachmentInfo.clearValue = ToVkColorClearValue(attachment.mClearColor);
		}

		renderingInfo.pColorAttachments = colorAttachments;
		renderingInfo.colorAttachmentCount = renderingAttachments.mNumColorAttachments;

		if (renderingAttachments.mDepthAttachment.mTexture.IsValid())
		{
			const Attachment& attachment = renderingAttachments.mDepthAttachment;

			const Texture* depthTexture = mGpu->AccessTexture(attachment.mTexture);
			TURBO_CHECK(depthTexture)

			vkDepthAttachmentInfo.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
			vkDepthAttachmentInfo.pNext = nullptr;

			vkDepthAttachmentInfo.imageView = depthTexture->mVkImageView;
			vkDepthAttachmentInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
			vkDepthAttachmentInfo.loadOp = ToVkLoadOp(attachment.mLoadOp);
			vkDepthAttachmentInfo.storeOp = ToVkStoreOp(attachment.mStoreOp);
			vkDepthAttachmentInfo.clearValue = ToVkDepthClearValue(attachment.mClearColor);

			renderingInfo.pDepthAttachment = &vkDepthAttachmentInfo;

			if (renderingAttachments.mNumColorAttachments == 0)
			{
				const Texture* depthTexture = mGpu->AccessTexture(attachment.mTexture);
				attachmentSize = depthTexture->GetSize2D();
			}
		}

		renderingInfo.renderArea.extent = VulkanConverters::ToExtent2D(attachmentSize);

		vkCmdBeginRendering(mVkCommandBuffer, &renderingInfo);
	}

	void CommandBuffer::EndRendering()
	{
   	vkCmdEndRendering(mVkCommandBuffer);
	}

	void CommandBuffer::SetViewport(const FViewport& viewport)
	{
		VkViewport vkViewport = {};
		vkViewport.x = static_cast<fp32>(viewport.Rect.Position.x);
		// Flip viewport
		vkViewport.y = static_cast<fp32>(viewport.Rect.Size.y) - static_cast<fp32>(viewport.Rect.Position.y);
		vkViewport.width = static_cast<fp32>(viewport.Rect.Size.x);
		// Flip viewport
		vkViewport.height = -static_cast<fp32>(viewport.Rect.Size.y);
		vkViewport.minDepth = viewport.MinDepth;
		vkViewport.maxDepth = viewport.MaxDepth;

		vkCmdSetViewport(mVkCommandBuffer, 0, 1, &vkViewport);
	}

	void CommandBuffer::SetScissor(const FRect2DInt& rect)
	{
		VkRect2D vkScissor = {};
		vkScissor.offset = VulkanConverters::ToOffset2D(rect.Position);
		vkScissor.extent = VulkanConverters::ToExtent2D(rect.Size);

		vkCmdSetScissor(mVkCommandBuffer, 0, 1, &vkScissor);
	}

	void CommandBuffer::Draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance)
	{
	   vkCmdDraw(mVkCommandBuffer, vertexCount, instanceCount, firstVertex, firstInstance);
	}

	void CommandBuffer::DrawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, i32 vertexOffset, u32 firstInstance)
	{
	   vkCmdDrawIndexed(mVkCommandBuffer, indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
	}

	void CommandBuffer::DrawIndirect(const DrawIndirectParams& params)
	{
		const Buffer* buffer = mGpu->AccessBuffer(params.mBuffer);
		vkCmdDrawIndirect(mVkCommandBuffer, buffer->mVkBuffer, params.mOffset, params.mDrawCount, params.mStride);
	}

	void CommandBuffer::DrawIndirectCount(const DrawIndirectCountParams& params)
	{
		const Buffer* buffer = mGpu->AccessBuffer(params.mBuffer);
		const Buffer* countBuffer = mGpu->AccessBuffer(params.mCountBuffer);
		vkCmdDrawIndirectCount(
			mVkCommandBuffer,
			buffer->mVkBuffer,
			params.mOffset,
			countBuffer->mVkBuffer,
			params.mCountOffset,
			params.mMaxDrawCount,
			params.mStride
		);
	}

	void CommandBuffer::BuildTLAS(const BuildTLASParams& buildTLASParams)
	{
		const Buffer* instanceDataBuffer = mGpu->AccessBuffer(buildTLASParams.mInstanceDataBuffer);
		const Buffer* scratchBuffer = mGpu->AccessBuffer(buildTLASParams.mScratchBuffer);
		const TLAS* tlas = mGpu->AccessTLAS(buildTLASParams.mTLAS);
		TURBO_CHECK(instanceDataBuffer && scratchBuffer && tlas)

		VkAccelerationStructureGeometryInstancesDataKHR instancesData = {};
		instancesData.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
		instancesData.pNext = nullptr;

		instancesData.arrayOfPointers = false;
		instancesData.data.deviceAddress = instanceDataBuffer->mDeviceAddress;

		VkAccelerationStructureGeometryKHR geometry = {};
		geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
		geometry.pNext = nullptr;

		geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
		geometry.geometry.instances = instancesData;

		VkAccelerationStructureBuildGeometryInfoKHR geometryInfo = {};
		geometryInfo.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
		geometryInfo.pNext = nullptr;

		geometryInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
		geometryInfo.flags = VK_BUILD_MICROMAP_PREFER_FAST_BUILD_BIT_EXT;
		geometryInfo.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		geometryInfo.geometryCount = 1;
		geometryInfo.pGeometries = &geometry;
		geometryInfo.scratchData.deviceAddress = scratchBuffer->mDeviceAddress;
		geometryInfo.dstAccelerationStructure = tlas->mVkAccelerationStructure;

		VkAccelerationStructureBuildRangeInfoKHR rangeInfo = {};
		rangeInfo.primitiveCount = instanceDataBuffer->mDeviceSize / sizeof(VkAccelerationStructureInstanceKHR);
		rangeInfo.primitiveOffset = 0;
		rangeInfo.firstVertex = 0;
		rangeInfo.transformOffset = 0;

		const VkAccelerationStructureBuildRangeInfoKHR* rangeInfoPtr = &rangeInfo;
		vkCmdBuildAccelerationStructuresKHR(mVkCommandBuffer, 1, &geometryInfo, &rangeInfoPtr);
	}

	void CommandBuffer::TransitionTexture(THandle<Texture> textureHandle, VkImageLayout srcLayout, VkImageLayout dstLayout)
	{
	   const Texture* texture = mGpu->AccessTexture(textureHandle);

		const VkImageMemoryBarrier2 imageMemoryBarrier = {
		   .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2,
			.pNext = nullptr,

			.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
			.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT,
			.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
			.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT,

			.oldLayout = srcLayout,
			.newLayout = dstLayout,

			.image = texture->mVkImage,
			.subresourceRange = {
			   .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
   			.baseMipLevel = 0,
            .levelCount = VK_REMAINING_MIP_LEVELS,
			   .baseArrayLayer = 0,
				.layerCount = VK_REMAINING_ARRAY_LAYERS,
			},
		};

		const VkDependencyInfo dependencyInfo = {
		   .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
		   .pNext = nullptr,

			.imageMemoryBarrierCount = 1,
			.pImageMemoryBarriers = &imageMemoryBarrier,
		};

		vkCmdPipelineBarrier2(mVkCommandBuffer, &dependencyInfo);
	}

#if WITH_DEBUG_RENDERING_FEATURES
	void CommandBuffer::BeginDebugUtilsLabel(const char* label, glm::float4 color)
	{
		VkDebugUtilsLabelEXT labelInfo = {
		   .sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT,
			.pNext = nullptr
		};
		labelInfo.pLabelName = label;
		labelInfo.color[0] = color.r;
		labelInfo.color[1] = color.g;
		labelInfo.color[2] = color.b;
		labelInfo.color[3] = color.a;

		vkCmdBeginDebugUtilsLabelEXT(mVkCommandBuffer, &labelInfo);
	}

	void CommandBuffer::EndDebugUtilsLabel()
	{
		vkCmdEndDebugUtilsLabelEXT(mVkCommandBuffer);
	}
#endif // WITH_DEBUG_RENDERING_FEATURES

	void CommandBuffer::Reset()
	{
		mCurrentPipeline = {};
		mbRecording = false;
	}

	VkCommandBufferSubmitInfo CommandBuffer::CreateSubmitInfo() const
	{
		VkCommandBufferSubmitInfo result = {};
		result.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
		result.pNext = nullptr;
		result.commandBuffer = mVkCommandBuffer;
		result.deviceMask = 0;

		return result;
	}

	void CommandBuffer::PushConstants(const void* pushConstants, u32 size)
	{
		const Pipeline* currentPipeline = mGpu->AccessPipeline(mCurrentPipeline);
		TURBO_CHECK(currentPipeline)

		VkShaderStageFlags stageFlagBits = VK_SHADER_STAGE_COMPUTE_BIT;
		if (currentPipeline->mVkBindPoint == VK_PIPELINE_BIND_POINT_GRAPHICS)
		{
			stageFlagBits = VK_SHADER_STAGE_ALL_GRAPHICS;
		}

		vkCmdPushConstants(mVkCommandBuffer, currentPipeline->mVkLayout, stageFlagBits, 0, size, pushConstants);
	}
} // namespace Turbo
