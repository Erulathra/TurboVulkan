#pragma once

#include "volk.h"

#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#include "vk_mem_alloc.h"

#define CHECK_VULKAN(EXPRESSION) TURBO_CHECK_MSG((EXPRESSION) == VK_SUCCESS, "Vulkan Error: {}", EXPRESSION)
#define CHECK_VULKAN_MSG(EXPRESSION, MESSAGE, ...) TURBO_CHECK_MSG((EXPRESSION) == VK_SUCCESS, "[Vulkan error: {}] " MESSAGE, EXPRESSION __VA_OPT__(,) __VA_ARGS__)

namespace Turbo
{
   inline constexpr u16 kInvalidSetIndex = I16_MAX;

	inline constexpr u8 kMaxColorAttachments = 8;
	inline constexpr u8 kMaxShaderStages = 5;
	inline constexpr u8 kMaxDescriptorsPerSet = 8;
	inline constexpr u32 kMaxFramesInFlight = 2;

	inline constexpr u32 kNumDescriptorSets = 2;

	inline constexpr u32 kMaxPushConstantSize = 256;

	inline constexpr u32 kVulkanVersion = VK_MAKE_VERSION(1, 3, 0);

	inline constexpr u32 kDefaultTimeout = 1000000000; // 1 second
	inline constexpr u32 kMaxTimeout = U32_MAX;

	using DeviceAddress = VkDeviceAddress;
	inline constexpr DeviceAddress kNullDeviceAddress = 0;

	using DeviceSize = VkDeviceSize;
	inline constexpr DeviceSize kMaxUniformBufferSize = 65536;

	constexpr u32 kInvalidBinding = std::numeric_limits<u32>::max();

	constexpr u32 kBufferPoolSize = 16384;
	constexpr u32 kTexturePoolSize = 1024;
	constexpr u32 kSamplerPoolSize = 128;
	constexpr u32 kPipelinePoolSize = 256;
	constexpr u32 kShaderStatePoolSize = 2 * kPipelinePoolSize;
	constexpr u32 kBLASPoolSize = 1024;
	constexpr u32 kTLASPoolSize = 16;

	constexpr SizeType kGPUArenaSize = 64 * Memory::kKibi;
}

template <>
struct fmt::formatter<VkResult> : formatter<i32>
{
	format_context::iterator format(VkResult result, format_context& ctx) const;
};
