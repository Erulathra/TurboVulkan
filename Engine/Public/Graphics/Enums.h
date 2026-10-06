#pragma once

namespace Turbo
{
	enum class EResourceType : u8
	{
		Texture,
		RWTexture,
		Sampler,
		TLAS,
	};

   enum struct EBufferFlags : u8
   {
	   None                         = 0,

	   UniformBuffer                = 1 << 0,
	   StorageBuffer                = 1 << 1,
	   IndexBuffer                  = 1 << 2,
	   IndirectBuffer               = 1 << 3,

	   CreateMapped                 = 1 << 4,

	   TransferSrc                  = 1 << 5,

	   AccelerationStructureStorage = 1 << 6,
	   AccelerationStructureInput   = 1 << 7,
   };
   DEFINE_ENUM_OPERATORS(EBufferFlags)

   enum struct ETextureType : u8
   {
	   Texture1D,
	   Texture2D,
	   Texture3D,
   };

   enum struct ETextureFlags : u8
   {
	   None = 0,

	   SampledImage = 1 << 1,
	   StorageImage = 1 << 2,
	   RenderTarget = 1 << 3,

	   Default = StorageImage
   };
   DEFINE_ENUM_OPERATORS(ETextureFlags)

   enum struct EQueueType : u8
   {
	   Graphics,
	   Compute,
	   CopyTransfer,
   };

   enum struct EFilter : u8
   {
	   Nearest,
	   Linear,
	   Cubic,
   };

   enum struct ESamplerAddressMode : u8
   {
	   Repeat,
	   MirroredRepeat,
	   ClampToEdge,
	   ClampToBorder,
	   MirrorClampToEdge,
   };

   enum struct EMipFilter : u8
   {
	   Nearest,
	   Linear,
   };

   enum struct EClearColor : u8
   {
	   TransparentBlack, // {0, 0, 0, 0}
	   OpaqueBlack,		 // {0, 0, 0, 1}
	   TransparentWhite, // {1, 1, 1, 0}
	   OpaqueWhite,		 // {1, 1, 1, 1}

	   Zero = OpaqueBlack,
	   One = OpaqueWhite
   };

   enum struct ELoadOp : u8
   {
	   Load,
	   Clear,
	   DontCare
   };

   enum struct EStoreOp : u8
   {
	   Store,
	   DontCare
   };

   enum struct EResolveMode : u8
   {
	   None,
	   SampleZero,
	   Average,
	   Min,
	   Max
   };

   enum struct ETextureLayout
   {
	   Undefined,
	   General,
	   ReadOnly,

	   ColorAttachment,
	   DepthStencilAttachment,

	   TransferSrc,
	   TransferDst,

	   PresentSrc
   };

   enum struct EResourceAccess
   {
	   Read,
	   ReadWrite,

	   HostWrite,
   };

   enum struct EAccelerationStructureType
   {
	   BLAS,
	   TLAS
   };

   constexpr VkBool32 ToVkBool(bool value) { return value ? VK_TRUE : VK_FALSE; }

   constexpr VkImageType ToVkImageType(ETextureType type)
   {
	   switch (type)
	   {
	   case ETextureType::Texture1D:
		   return VK_IMAGE_TYPE_1D;
	   case ETextureType::Texture2D:
		   return VK_IMAGE_TYPE_2D;
	   case ETextureType::Texture3D:
		   return VK_IMAGE_TYPE_3D;
		   InvalidDefaultCase;
	   }
	}

	constexpr VkImageViewType ToVkImageViewType(ETextureType type)
	{
		switch (type)
		{
		case ETextureType::Texture1D:
			return VK_IMAGE_VIEW_TYPE_1D;
		case ETextureType::Texture2D:
			return VK_IMAGE_VIEW_TYPE_2D;
		case ETextureType::Texture3D:
			return VK_IMAGE_VIEW_TYPE_3D;
		InvalidDefaultCase;
		}
	}

	constexpr VkFilter ToVkFilter(EFilter filter)
	{
		switch (filter)
		{
		case EFilter::Nearest:
			return VK_FILTER_NEAREST;
		case EFilter::Linear:
			return VK_FILTER_LINEAR;
		case EFilter::Cubic:
			return VK_FILTER_CUBIC_IMG;
		InvalidDefaultCase;
		}
	}

	constexpr VkSamplerAddressMode ToVkSamplerAddressMode(ESamplerAddressMode addressMode)
	{
		switch (addressMode)
		{
		case ESamplerAddressMode::Repeat:
			return VK_SAMPLER_ADDRESS_MODE_REPEAT;
		case ESamplerAddressMode::MirroredRepeat:
			return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
		case ESamplerAddressMode::ClampToEdge:
			return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		case ESamplerAddressMode::ClampToBorder:
			return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
		case ESamplerAddressMode::MirrorClampToEdge:
			return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
		InvalidDefaultCase;
		}
	}

	constexpr VkSamplerMipmapMode ToVkSamplerMipmapMode(EMipFilter mipFilter)
	{
		switch (mipFilter)
		{
		case EMipFilter::Nearest:
		   return VK_SAMPLER_MIPMAP_MODE_NEAREST;
		case EMipFilter::Linear:
         return VK_SAMPLER_MIPMAP_MODE_LINEAR;
		InvalidDefaultCase;
		}
	}

	constexpr VkAttachmentLoadOp ToVkLoadOp(ELoadOp loadOp)
	{
		switch (loadOp)
		{
		case ELoadOp::Load:
   		return VK_ATTACHMENT_LOAD_OP_LOAD;
		case ELoadOp::Clear:
   		return VK_ATTACHMENT_LOAD_OP_CLEAR;
		case ELoadOp::DontCare:
			return VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		InvalidDefaultCase;
		}
	}

	constexpr VkAttachmentStoreOp ToVkStoreOp(EStoreOp storeOp)
	{
		switch (storeOp)
		{
		case EStoreOp::Store:
		   return VK_ATTACHMENT_STORE_OP_STORE;
		case EStoreOp::DontCare:
         return VK_ATTACHMENT_STORE_OP_DONT_CARE;
		InvalidDefaultCase;
		}
	}

	constexpr VkClearValue ToVkColorClearValue(EClearColor clearColor)
	{
	   VkClearValue result = {};

		switch (clearColor)
		{
		case EClearColor::TransparentBlack:
			result.color = {0.f, 0.f, 0.f, 0.f};
			break;
		case EClearColor::OpaqueBlack:
			result.color = {0.f, 0.f, 0.f, 1.f};
			break;
		case EClearColor::TransparentWhite:
			result.color = {1.f, 1.f, 1.f, 0.f};
			break;
		case EClearColor::OpaqueWhite:
			result.color = {1.f, 1.f, 1.f, 1.f};
			break;
		InvalidDefaultCase;
		}

		return result;
	}

	constexpr VkClearValue ToVkDepthClearValue(EClearColor clearColor)
	{
      VkClearValue result = {};

		switch (clearColor)
		{
		case EClearColor::Zero:
			result.depthStencil = {0.f, 0};
			break;
		case EClearColor::One:
   		result.depthStencil = {1.f, 0};
   		break;
		InvalidDefaultCase;
		}

		return result;
	}

	constexpr VkResolveModeFlagBits ToVkResolveMode(EResolveMode mode)
	{
		switch (mode) {
		case EResolveMode::None:
   		return VK_RESOLVE_MODE_NONE;
		case EResolveMode::SampleZero:
   		return VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
		case EResolveMode::Average:
   		return VK_RESOLVE_MODE_AVERAGE_BIT;
		case EResolveMode::Min:
   		return VK_RESOLVE_MODE_MIN_BIT;
		case EResolveMode::Max:
   		return VK_RESOLVE_MODE_MAX_BIT;
		InvalidDefaultCase;
		}

		return VK_RESOLVE_MODE_NONE;
	}

	constexpr VkImageLayout ToVkImageLayout(ETextureLayout layout)
	{
		switch (layout)
		{
		case ETextureLayout::Undefined:
			return VK_IMAGE_LAYOUT_UNDEFINED;
		case ETextureLayout::General:
			return VK_IMAGE_LAYOUT_GENERAL;
		case ETextureLayout::ReadOnly:
			return VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
		case ETextureLayout::ColorAttachment:
			return VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		case ETextureLayout::DepthStencilAttachment:
			return VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		case ETextureLayout::TransferSrc:
			return VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
		case ETextureLayout::TransferDst:
			return VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
		case ETextureLayout::PresentSrc:
			return VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
		InvalidDefaultCase;
		}

		return VK_IMAGE_LAYOUT_UNDEFINED;
	}

	constexpr ETextureLayout FromVkImageLayout(VkImageLayout layout)
	{
		switch (layout)
		{
		case VK_IMAGE_LAYOUT_UNDEFINED:
			return ETextureLayout::Undefined;
		case VK_IMAGE_LAYOUT_GENERAL:
			return ETextureLayout::General;
		case VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL:
			return ETextureLayout::ReadOnly;
		case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
			return ETextureLayout::ColorAttachment;
		case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
			return ETextureLayout::DepthStencilAttachment;
		case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
			return ETextureLayout::TransferSrc;
		case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
			return ETextureLayout::TransferDst;
		case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
			return ETextureLayout::PresentSrc;
		InvalidDefaultCase;
		}

		return ETextureLayout::Undefined;
	}

	/* ToStrings */
	constexpr LiteralString ToString(EAccelerationStructureType type)
	{
		switch (type)
		{
		case EAccelerationStructureType::BLAS:
			return "BLAS";
		case EAccelerationStructureType::TLAS:
			return "TLAS";
			InvalidDefaultCase;
		}

		return "Invalid";
	}

	constexpr LiteralString ToString(VkPresentModeKHR mode)
	{
		switch (mode)
		{
		case VK_PRESENT_MODE_IMMEDIATE_KHR:
			return "Immediate";
		case VK_PRESENT_MODE_MAILBOX_KHR:
			return "Mailbox";
		case VK_PRESENT_MODE_FIFO_KHR:
			return "FIFO";
		case VK_PRESENT_MODE_FIFO_RELAXED_KHR:
			return "FIFO Relaxed";
		InvalidDefaultCase;
		}

		return "Invalid";
	}
}
