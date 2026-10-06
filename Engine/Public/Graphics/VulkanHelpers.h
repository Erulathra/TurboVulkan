#pragma once

#include "Graphics/GraphicsCore.h"

namespace Turbo
{
	namespace TextureFormat
	{
		constexpr bool HasDepth(VkFormat v)
		{
		   return (v >= VK_FORMAT_D16_UNORM && v < VK_FORMAT_S8_UINT)
				|| (v >= VK_FORMAT_D16_UNORM_S8_UINT && v <= VK_FORMAT_D32_SFLOAT_S8_UINT);
		}
		constexpr bool HasStencil(VkFormat v)
		{
   		return v >= VK_FORMAT_S8_UINT && v <= VK_FORMAT_D32_SFLOAT_S8_UINT;
		}
		constexpr bool HasDepthOrStencil(VkFormat v)
		{
   		return v >= VK_FORMAT_D16_UNORM && v <= VK_FORMAT_D32_SFLOAT_S8_UINT;
		}
	}

	namespace VulkanConverters
	{
		inline VkExtent2D ToExtent2D(const glm::uvec2& size) { return {size.x, size.y}; }
		inline VkExtent3D ToExtent3D(const glm::uvec3& size) { return {size.x, size.y, size.z}; }

		inline VkOffset2D ToOffset2D(const glm::ivec2& size) { return {size.x, size.y}; }
		inline VkOffset3D ToOffset3D(const glm::ivec3& size) { return {size.x, size.y, size.z}; }
	}

	constexpr VkColorComponentFlags kRGBABits
      = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

	constexpr VkColorComponentFlags kRGBBits
		= VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;

	constexpr LiteralString GetShaderStageName(VkShaderStageFlagBits stage)
	{
		switch (stage)
		{
		case VK_SHADER_STAGE_VERTEX_BIT:
			return "Vertex";
		case VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT:
			return "TessellationControl";
		case VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT:
			return "TessellationEvaluation";
		case VK_SHADER_STAGE_GEOMETRY_BIT:
			return "Geometry";
		case VK_SHADER_STAGE_FRAGMENT_BIT:
			return "Fragment";
		case VK_SHADER_STAGE_COMPUTE_BIT:
			return "Compute";
		case VK_SHADER_STAGE_RAYGEN_BIT_KHR:
			return "ReyGen";
		case VK_SHADER_STAGE_ANY_HIT_BIT_KHR:
			return "AnyHit";
		case VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR:
			return "ClosestHit";
		case VK_SHADER_STAGE_MISS_BIT_KHR:
			return "Miss";
		case VK_SHADER_STAGE_INTERSECTION_BIT_KHR:
			return "Intersection";
		case VK_SHADER_STAGE_CALLABLE_BIT_KHR:
			return "Callable";
		case VK_SHADER_STAGE_TASK_BIT_EXT:
			return "Task";
		case VK_SHADER_STAGE_MESH_BIT_EXT:
			return "Mesh";
		InvalidDefaultCase;
		}
	}

	constexpr LiteralString GetShaderEntryPointName(VkShaderStageFlagBits stage)
	{
		switch (stage)
		{
		case VK_SHADER_STAGE_COMPUTE_BIT:
			return "main";
		case VK_SHADER_STAGE_VERTEX_BIT:
			return "vsMain";
		case VK_SHADER_STAGE_FRAGMENT_BIT:
			return "psMain";
		InvalidDefaultCase;
		}
	}
}
