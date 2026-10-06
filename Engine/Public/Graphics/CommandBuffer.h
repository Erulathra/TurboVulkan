#pragma once

#include "Core/DataStructures/Handle.h"
#include "Graphics/Enums.h"
#include "Core/Math/Color.h"
#include "Graphics/GraphicsCore.h"
#include "Graphics/Resources.h"
#include "Graphics/VulkanHelpers.h"

namespace Turbo
{
	class GPUDevice;

	struct Attachment
	{
		THandle<Texture> mTexture = {};
		ELoadOp mLoadOp = ELoadOp::Load;
		EStoreOp mStoreOp = EStoreOp::Store;
		EClearColor mClearColor = EClearColor::Zero;
	};

	struct RenderingAttachments
	{
		u32 mNumColorAttachments = 0;
		Attachment mColorAttachments[kMaxColorAttachments];
		Attachment mDepthAttachment = {};

		RenderingAttachments& Reset();
		RenderingAttachments& AddColorAttachment(const Attachment& attachment)
		{
			mColorAttachments[mNumColorAttachments++] = attachment;
			return *this;
		}
		RenderingAttachments& SetDepthAttachment(const Attachment& attachment)
		{
			mDepthAttachment = attachment;
			return *this;
		}
	};

	struct ClearImageParams
	{
		THandle<Texture> textureHandle;
		glm::vec4 color = ELinearColor::kBlack;
		VkImageLayout layout = VK_IMAGE_LAYOUT_GENERAL;
	};

	struct BlitImageParams
	{
		THandle<Texture> src = {};
		FRect2DInt srcRect = {};
		THandle<Texture> dst = {};
		FRect2DInt dstRect = {};
		EFilter filter = EFilter::Linear;
	};

	struct CopyBufferParams
	{
		THandle<Buffer> mSrc = {};
		DeviceSize mSrcOffset = 0;

		THandle<Buffer> mDst = {};
		DeviceSize mDstOffset = 0;

		DeviceSize mSize = 0;
	};

	struct DrawIndirectParams
	{
		THandle<Buffer> mBuffer = {};
		DeviceSize mOffset = 0;
		u32 mDrawCount = 0;
		u32 mStride = 0;
	};

	struct DrawIndirectCountParams
	{
		THandle<Buffer> mBuffer = {};
		DeviceSize mOffset = 0;
		THandle<Buffer> mCountBuffer = {};
		DeviceSize mCountOffset = 0;
		u32 mMaxDrawCount = 0;
		u32 mStride = 0;
	};

	struct BuildTLASParams
	{
		THandle<AccelerationStructure> mTLAS;
		THandle<Buffer> mInstanceDataBuffer;
		THandle<Buffer> mScratchBuffer;
	};

	struct CommandBuffer
	{
	   /* Data */
		GPUDevice* mGpu = nullptr;
		VkCommandBuffer mVkCommandBuffer = nullptr;
		THandle<Pipeline> mCurrentPipeline = {};
		FName mName = {};
		bool mbRecording = false;

	   /* Public API */
		void ClearImage(const ClearImageParams& params);
		void BlitImage(const BlitImageParams& params);

		void CopyBuffer(THandle<Buffer> src, THandle<Buffer> dst, DeviceSize size);
		void CopyBuffer(const CopyBufferParams& copyBufferInfo);
		void CopyBufferToTexture(THandle<Buffer> src, THandle<Texture> dst, u32 mipIndex, DeviceSize bufferOffset = 0);
		void FillBuffer(THandle<Buffer> dst, DeviceSize offset, DeviceSize size, u32 value);

		void BindPipeline(THandle<Pipeline> pipelineHandle);
		void BindIndexBuffer(THandle<Buffer> indexBuffer);

		void Dispatch(const glm::uint3& groupCount);

		void BeginRendering(const RenderingAttachments& renderingAttachments);
		void EndRendering();

		void SetViewport(const FViewport& viewport);
		void SetScissor(const FRect2DInt& rect);

		void Draw(u32 vertexCount, u32 instanceCount = 1, u32 firstVertex = 0, u32 firstInstance = 0);
		void DrawIndexed(u32 indexCount, u32 instanceCount = 1, u32 firstIndex = 0, i32 vertexOffset = 0, u32 firstInstance = 0);
		void DrawIndirect(const DrawIndirectParams& params);
		void DrawIndirectCount(const DrawIndirectCountParams& params);

		void PushConstants(const void* pushConstants, u32 size);

		void BuildTLAS(const BuildTLASParams& buildTLASParams);

		// NOTE(SS): Temp internal methods.
		void TransitionTexture(THandle<Texture> texture, VkImageLayout srcLayout, VkImageLayout dstLayout);
		void BindDescriptorSet(VkDescriptorSet vkDescriptorSet, u32 setIndex = 0);

#if WITH_DEBUG_RENDERING_FEATURES
		void BeginDebugUtilsLabel(const char* label, glm::float4 color = ELinearColor::kWhite);
		void EndDebugUtilsLabel();
#endif // WITH_DEBUG_RENDERING_FEATURES

		/* Internal */
		void extracted(VkCommandBufferBeginInfo& beginInfo);
		void Begin();
		void End();
		void Reset();
	};

} // Turbo
