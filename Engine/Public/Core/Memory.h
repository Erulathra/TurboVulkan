#pragma once

#include "CommonMacros.h"
#include "CommonTypeDefs.h"
#include <cstddef>
#include <cstring>

namespace Turbo::Memory
{
	template<typename T>
	requires std::is_integral_v<T> || std::is_pointer_v<T>
	constexpr T Align4(T value)
	{
      return (T)(((iPtr)value + 3) & ~3);
	}

	template<typename T>
	requires std::is_integral_v<T> || std::is_pointer_v<T>
	constexpr T Align16(T value)
	{
      return (T)(((iPtr)value + 15) & ~15);
	}

	/* memory operations aliases */

	inline void MemSet(void* dst, u8 bits, SizeType numBytes) { memset(dst, bits, numBytes); }
	inline void MemZero(void* dst, SizeType numBytes) { MemSet(dst, 0, numBytes); }
	inline void Memcpy(void* dst, const void* src, SizeType numBytes) { memcpy(dst, src, numBytes); }

	/* System allocation aliases */

	inline void* Malloc(size_t size) { return FPlatform::Malloc(size); }
	inline void Free(void* memory) { return FPlatform::Free(memory); }

	inline void* AlignedMalloc(SizeType alignment, SizeType size)
	{
      TURBO_CHECK(glm::isPowerOfTwo(alignment))
      return FPlatform::AlignedMalloc(alignment, size);
	}

	inline void AlignedFree(void* memory)
	{
	   return FPlatform::AlignedFree(memory);
	}
}
