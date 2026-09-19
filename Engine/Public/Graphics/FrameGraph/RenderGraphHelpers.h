#pragma once

#include "Core/DataStructures/Handle.h"
#include "Graphics/CommandBuffer.h"
#include "Graphics/Resources.h"

/*
 * TODO(SS): Consider merging buffer and texture into Plex.
 */

namespace Turbo
{
	class GPUDevice;
	struct Texture;

	struct FRGPassHandle
	{
		[[nodiscard]] bool IsValid() const { return mIndex != std::numeric_limits<u16>::max(); }

		u32 mIndex = std::numeric_limits<u16>::max();

		friend bool operator==(const FRGPassHandle& lhs, const FRGPassHandle& rhs)
		{
			return lhs.mIndex == rhs.mIndex;
		}

		friend bool operator!=(const FRGPassHandle& lhs, const FRGPassHandle& rhs)
		{
			return !(lhs == rhs);
		}
	};

	enum class ERGResourceType : u8
	{
		Invalid,
		Texture,
		Buffer
	};

	struct FRGResourceHandle
	{
   	/* Constants */
		static constexpr u32 kTypeMask = 0xE0000000;
		static constexpr u32 kExternalMax = 0x10000000;
		static constexpr u32 kIndexMask = 0x0FFFFFFF;
		static constexpr u32 kInvalidHandle = 0xFFFFFFFF;

		static_assert(kTypeMask | kExternalMax | kIndexMask == 0xFFFFFFFF);

		/* Data */
		u32 mHandle = kInvalidHandle;

		/* Interface */
		FRGResourceHandle() = default;
		FRGResourceHandle(ERGResourceType type, u32 index, bool bExternal = false)
		{
			mHandle = static_cast<u32>(type) << std::countr_zero(kTypeMask)
				| (bExternal ? 1u : 0u) << std::countr_zero(kExternalMax)
				| index << std::countr_zero(kIndexMask);
		}

		[[nodiscard]] bool IsValid() const { return mHandle != kInvalidHandle; }
		[[nodiscard]] ERGResourceType GetType() const
		{
			return static_cast<ERGResourceType>((mHandle & kTypeMask) >> std::countr_zero(kTypeMask));
		}

		[[nodiscard]] bool IsExternal() const { return (mHandle & kExternalMax) != 0; }
		[[nodiscard]] u32 GetIndex() const { return (mHandle & kIndexMask) >> std::countr_zero(kIndexMask); }

		/* Operators */
		friend bool operator==(const FRGResourceHandle& lhs, const FRGResourceHandle& rhs)
		{
			return lhs.mHandle == rhs.mHandle;
		}

		friend bool operator!=(const FRGResourceHandle& lhs, const FRGResourceHandle& rhs)
		{
			return !(lhs == rhs);
		}

		FRGResourceHandle(const FRGResourceHandle& other) = default;
		FRGResourceHandle& operator=(const FRGResourceHandle& other) = default;
	};
}

template <>
struct std::hash<Turbo::FRGResourceHandle>
{
	size_t operator()(Turbo::FRGResourceHandle handle) const noexcept
	{
		return static_cast<u64>(handle.mHandle) << 32;
	}
};

namespace Turbo
{
	enum class EPassType
	{
		Undefined,
		Graphics,
		Compute,
		Transfer
	};

	struct FRGTextureInfo
	{
		u16 mWidth = 1;
		u16 mHeight = 1;
		u16 mDepth = 1;

		VkFormat mFormat = VK_FORMAT_UNDEFINED;
		ETextureFlags::Type mFlags = ETextureFlags::None;

		/* If valid, the texture is external */
		THandle<Texture> mExternalTextureHandle = {};

		/* Valid only if the texture is external */
		ETextureLayout mInitialLayout = ETextureLayout::Undefined;
		ETextureLayout mFinalLayout = ETextureLayout::Undefined;

		FName mName = {};

		[[nodiscard]] bool IsValid() const;
	};

	struct FRGBufferInfo
	{
		DeviceSize mSize = 0;
		EBufferFlags::Type mBufferFlags = EBufferFlags::None;

		/* If valid, the buffer is external */
		THandle<Buffer> mExternalBufferHandle = {};

		FName mName = {};

		[[nodiscard]] bool IsValid() const;
	};

	struct FRGBufferMemoryBarrier
	{
		VkPipelineStageFlags2 mSrcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
		VkPipelineStageFlags2 mDstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;

		VkAccessFlags2 mSrcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
		VkAccessFlags2 mDstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;

		FRGResourceHandle mBuffer = {};

		VkBufferMemoryBarrier2 ToVkBufferBarrier(GPUDevice* gpu, THandle<Buffer> bufferHandle) const;
	};

	struct FRGTextureMemoryBarrier
	{
		ETextureLayout mOldLayout = ETextureLayout::Undefined;
		ETextureLayout mNewLayout = ETextureLayout::Undefined;

		VkPipelineStageFlags2 mSrcStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
		VkPipelineStageFlags2 mDstStageMask = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;

		VkAccessFlags2 mSrcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
		VkAccessFlags2 mDstAccessMask = VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT;

		FRGResourceHandle mTexture = {};

		VkImageMemoryBarrier2 ToVkImageBarrier(GPUDevice* gpu, THandle<Texture> textureHandle) const;
	};

	struct FRGResourceLifetime
	{
		u16 mFirstPass = U16_MAX;
		u16 mLastPass = 0;
	};

	struct FRGBufferUpload
	{
		FRGResourceHandle mTargetBuffer = {};
		void* mData = nullptr;
		size_t mDataSize = 0;
		size_t mOffset = 0;
	};

	struct FCreateAndUploadBuffer
	{
		void* mData = nullptr;
		DeviceSize mSize = 0;
		EBufferFlags::Type mBufferFlags = EBufferFlags::None;
		FName mName = {};
	};

	struct FRGAttachment
	{
		FRGResourceHandle mTexture = {};
		ELoadOp mLoadOp = ELoadOp::Load;
		EStoreOp mStoreOp = EStoreOp::Store;
		EClearColor mClearColor = EClearColor::Zero;

		FRGResourceHandle mResolveTexture = {};
		EResolveMode mResolveMode = EResolveMode::Average;

		bool IsValid() const { return mTexture.GetType() == ERGResourceType::Texture && mTexture.IsValid(); }
	};
}
