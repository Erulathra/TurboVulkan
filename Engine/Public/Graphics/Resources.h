#pragma once

#include "Core/DataStructures/Handle.h"
#include "Enums.h"
#include "Graphics/GraphicsCore.h"

namespace Turbo
{
	struct PipelineBuilder;

	constexpr u32 kNilBinding = 0;

	enum class EResourceType : u8
	{
		Texture,
		RWTexture,
		Sampler,
		TLAS,

		None,
	};

	namespace BindlessResourcesBindings
	{
		constexpr u32 kSampledImage = 0;
		constexpr u32 kStorageImage = 1;
		constexpr u32 kSampler = 2;
		constexpr u32 kTLAS = 3;
	}

	struct BindlessResourceUpdateRequest
	{
		EResourceType mType = EResourceType::None;
		u32 mBindingIndex = kNilBinding;
		FHandle mHandle = FHandle();
	};

	/* Vulkan object abstractions */
	struct Buffer
	{
		VkBuffer mVkBuffer = nullptr;

		DeviceSize mDeviceSize = {};
		DeviceAddress mDeviceAddress = {};
		ByteType* mMappedAddress = nullptr;

		VmaAllocation mAllocation = nullptr;
		u8 mBufferFlags = EBufferFlags::None;

		THandle<Buffer> mHandle = {};
		FName mName;

		[[nodiscard]] constexpr bool IsValid() const { return mHandle.IsValid(); }
		explicit constexpr operator bool() const {return IsValid();}
	};

	struct Sampler
	{
		VkSampler mVkSampler = nullptr;

		EFilter mMinFilter = EFilter::Nearest;
		EFilter mMagFilter = EFilter::Nearest;
		EMipFilter mMipFilter = EMipFilter::Nearest;

		ESamplerAddressMode mAddressMode = ESamplerAddressMode::Repeat;

		THandle<Sampler> mHandle;
		FName mName = {};

		[[nodiscard]] constexpr bool IsValid() const { return mHandle.IsValid(); }
		explicit constexpr operator bool() const {return IsValid();}
	};

	struct Texture
	{
		VkImage mVkImage = nullptr;
		VkImageView mVkImageView = nullptr;
		VmaAllocation mAllocation = nullptr;

		ETextureFlags::Type mFlags = ETextureFlags::None;

		// TODO(SS): Replace with Turbo Variant
		VkFormat mFormat = VK_FORMAT_UNDEFINED;

		u16 mWidth = 1;
		u16 mHeight = 1;
		u16 mDepth = 1;
		u8 mNumMips = 1;

		THandle<Texture> mHandle = {};
		FName mName = {};

		[[nodiscard]] glm::int2 GetSize2D() const { return glm::ivec2{mWidth, mHeight}; }
		[[nodiscard]] glm::int3 GetSize3D() const { return glm::ivec3{mWidth, mHeight, mDepth}; }

		[[nodiscard]] constexpr bool IsValid() const { return mHandle.IsValid(); }
		explicit constexpr operator bool() const {return IsValid();}
	};

	struct ShaderState
	{
	   VkPipelineShaderStageCreateInfo mShaderStageCrateInfo[kMaxShaderStages];
		u32 mNumActiveShaders = 0;

		bool mbGraphicsPipeline = true;

		THandle<ShaderState> mHandle;
		FName mName;

		[[nodiscard]] constexpr bool IsValid() const { return mHandle.IsValid(); }
		explicit constexpr operator bool() const {return IsValid();}
	};

	struct Binding
	{
		VkDescriptorType mType = VK_DESCRIPTOR_TYPE_SAMPLER;
		u16 mIndex = 0;
		u16 mCount = 0;
		VkDescriptorBindingFlags mFlags = 0;

		FName mName;
	};

	struct DescriptorSetLayout
	{
		VkDescriptorSetLayout mVkLayout = nullptr;

		THandle<DescriptorSetLayout> mHandle = {};

		[[nodiscard]] constexpr bool IsValid() const { return mHandle.IsValid(); }
		explicit constexpr operator bool() const {return IsValid();}
	};

	struct Pipeline
	{
		VkPipeline mVkPipeline = nullptr;
		VkPipelineLayout mVkLayout = nullptr;

		VkPipelineBindPoint mVkBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;

		THandle<ShaderState> mShaderState = {};
		PipelineBuilder* mPipelineBuilder = nullptr; // NOTE(SS): Allows to recompile pipeline at runtime. Replace with handle?

		THandle<Pipeline> mHandle;
		FName mName;

		[[nodiscard]] constexpr bool IsValid() const { return mHandle.IsValid(); }
		explicit constexpr operator bool() const {return IsValid();}
	};

	enum class EAccelerationStructureType
	{
	   BLAS,
		TLAS
	};

	struct AccelerationStructure
	{
		VkAccelerationStructureKHR mVkAccelerationStructure = nullptr;
		DeviceAddress mDeviceAddress = 0;
		THandle<Buffer> mBuffer = {};
		EAccelerationStructureType mType = EAccelerationStructureType::BLAS;

		FHandle mHandle = {};
		FName mName = {};

		[[nodiscard]] constexpr bool IsValid() const { return mHandle.IsValid(); }
		explicit constexpr operator bool() const {return IsValid();}
	};

	struct BLAS : AccelerationStructure
	{
	};
	static_assert(sizeof(BLAS) == sizeof(AccelerationStructure));

	struct TLAS : AccelerationStructure
	{
	};
	static_assert(sizeof(TLAS) == sizeof(AccelerationStructure));

	/** Vulkan object abstractions end */

} // Turbo

#undef RESOURCE_BODY
