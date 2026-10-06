#pragma once

#include "CommonTypeDefs.h"
#include "Core/DataStructures/ArrayView.h"
#include "Core/DataStructures/Stack.h"
#include "Graphics/Enums.h"
#include "Graphics/GraphicsCore.h"
#include "Resources.h"
#include "VulkanHelpers.h"

#include "volk.h"

namespace Turbo
{
	struct BufferBuilder
	{
	   /* Data */
		EBufferFlags mBufferFlags = EBufferFlags::None;
		DeviceSize mSize = 0;
		const void* mInitialData = nullptr;
		FName mName = {};

      /* Constructors */
		static BufferBuilder CreateStagingBuffer(const void* data, u32 size);
		static BufferBuilder CreateStagingBuffer(u32 size);
		static BufferBuilder CreateStagingBuffer(TArrayView<ByteType> data);
		static BufferBuilder CreateScratchBuffer(u32 size);
	};

	struct TextureBuilder
	{
	   /* Data */
   	u16 mWidth = 1;
   	u16 mHeight = 1;
   	u16 mDepth = 1;
   	u8 mNumMips = 1;
   	ETextureFlags mFlags = ETextureFlags::None;

   	VkFormat mFormat = VK_FORMAT_UNDEFINED;
   	ETextureType mType = ETextureType::Texture2D;

   	FName mName;

      /* Constructors */
      inline static TextureBuilder Create2D(glm::uint2 size, VkFormat format, FName name, ETextureFlags flags = ETextureFlags::Default)
      {
         return {
            .mWidth = SafeTrunc<u16>(size.x),
            .mDepth = SafeTrunc<u16>(size.y),
            .mFlags = flags,
            .mFormat = format,
            .mName = name,
         };
      }
	};

	struct SamplerBuilder
	{
	   EFilter mMinFilter = EFilter::Nearest;
	   EFilter mMagFilter = EFilter::Nearest;
		EMipFilter mMipFilter = EMipFilter::Nearest;

		ESamplerAddressMode mAddressMode = ESamplerAddressMode::Repeat;

		FName mName;
	};

	struct DescriptorSetLayoutBuilder
	{
      TStaticStack<Binding, kMaxDescriptorsPerSet> mBindings;
   	u16 mSetIndex = 0;
   	VkDescriptorSetLayoutCreateFlags mFlags = 0;

   	FName mName;
	};

	struct RasterizationBuilder
	{
		VkCullModeFlags mCullMode = VK_CULL_MODE_BACK_BIT;
		VkPolygonMode mPolygonMode = VK_POLYGON_MODE_FILL;
		VkFrontFace mFrontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	};

	struct DepthStencilBuilder
	{
		VkCompareOp mDepthCompareOperator = VK_COMPARE_OP_GREATER;

		bool mbEnableDepthTest : 1 = false;
		bool mbEnableWriteDepth : 1 = false;
		bool mbEnableStencil : 1 = false;
	};

	struct BlendState
	{
	public:
		VkBlendFactor mSrcColorFactor = VK_BLEND_FACTOR_ONE;
		VkBlendFactor mDstColorFactor = VK_BLEND_FACTOR_ONE;
		VkBlendOp mColorOperator = VK_BLEND_OP_ADD;

		VkBlendFactor mSrcAlphaFactor = VK_BLEND_FACTOR_ONE;
		VkBlendFactor mDstAlphaFactor = VK_BLEND_FACTOR_ONE;
		VkBlendOp mAlphaOperator = VK_BLEND_OP_ADD;

		VkColorComponentFlags mComponentMask = kRGBABits;

		bool mbBlendEnabled = false;

	public:
		static BlendState CreateNoBlending()
		{
			return {};
		}

		static BlendState CreateAdditiveBlending()
		{
		   BlendState result = {};

		   result.mSrcColorFactor = VK_BLEND_FACTOR_SRC_ALPHA;
		   result.mDstColorFactor = VK_BLEND_FACTOR_ONE;
			result.mColorOperator = VK_BLEND_OP_ADD;

         result.mSrcAlphaFactor = VK_BLEND_FACTOR_ONE;
         result.mDstColorFactor = VK_BLEND_FACTOR_ZERO;
        	result.mColorOperator = VK_BLEND_OP_ADD;

         result.mbBlendEnabled = true;

			return result;
		}

		static BlendState CreateAlphaBlending()
		{
		   BlendState result = {};

		   result.mSrcColorFactor = VK_BLEND_FACTOR_SRC_ALPHA;
		   result.mDstColorFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
			result.mColorOperator = VK_BLEND_OP_ADD;

         result.mSrcAlphaFactor = VK_BLEND_FACTOR_ONE;
         result.mDstColorFactor = VK_BLEND_FACTOR_ZERO;
        	result.mColorOperator = VK_BLEND_OP_ADD;

         result.mbBlendEnabled = true;

			return result;
		}
	};

	struct ShaderStage
	{
		FName mShaderName;
		VkShaderStageFlagBits mStage;
	};

	struct PipelineRenderingBuilder
	{
	   TStaticStack<VkFormat, kMaxColorAttachments> mColorAttachmentFormats;
   	VkFormat mDepthAttachmentFormat = VK_FORMAT_UNDEFINED;
	};

	using ShaderStateBuilder = TStaticStack<ShaderStage, kMaxShaderStages>;
	using BlendStateBuilder = TStaticStack<BlendState, kMaxColorAttachments>;

	struct PipelineBuilder
	{
		RasterizationBuilder mRasterizationBuilder;
		DepthStencilBuilder mDepthStencilBuilder;
		BlendStateBuilder mBlendStateBuilder;
      ShaderStateBuilder mShaderStateBuilder;
		PipelineRenderingBuilder mPipelineRenderingBuilder;
		VkPrimitiveTopology mTopology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

		u32 mPushConstantSize = 0;

		FName mName = FName();
	};

	struct BLASBuilder
	{
   	VkFormat mVertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
		VkIndexType mIndexType = VK_INDEX_TYPE_UINT32;
		THandle<Buffer> mVertexBuffer = {};
		THandle<Buffer> mIndexBuffer = {};

		u32 mNumVertices = 0;

		VkGeometryTypeKHR mGeometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
		VkGeometryFlagsKHR mGeometryFlags = VK_GEOMETRY_OPAQUE_BIT_KHR;

		FName mName = {};
	};

	struct TLASBuilder
	{
		u32 mNumInstances = 0;
		FName mName = {};
	};

	struct AccelerationStructureSizeInfo
	{
		DeviceSize mAccelerationStructureSize;
		DeviceSize mBuildScratchSize;
		DeviceSize mUpdateScratchSize;
	};
}

#undef BUILDER_BODY
