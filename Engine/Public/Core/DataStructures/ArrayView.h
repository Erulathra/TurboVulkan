#pragma once

#include "CommonMacros.h"
#include "CommonTypeDefs.h"

namespace Turbo
{
	/* Non owning view of continues memory */
	template <typename T>
	struct TArrayView
	{
		using Iterator = T*;

		/* Data */
		T* mBegin;
		SizeType mSize;

		/* Operators */
		T& operator[](SizeType index)
		{
			TURBO_CHECK(index >= 0 && index < mSize)
			return *(mBegin + index);
		}

		const T& operator[](SizeType index) const
		{
			TURBO_CHECK(index >= 0 && index < mSize)
			return *(mBegin + index);
		}

		/* Iterators */
		Iterator begin() { return mBegin; }
		Iterator end() { return mBegin + mSize; }
	};

	template<typename T>
	TArrayView<T> MakeView(T* begin, SizeType size)
	{
	   return {.mBegin = begin, .mSize = size};
	}

	using DataView = TArrayView<u8>;

	template<typename T>
	DataView MakeDataView(T* objectPtr)
	{
		return {(u8*)objectPtr, sizeof(T)};
	}

	template<typename T>
	DataView MakeDataView(T& objectPtr)
	{
		return {(u8*)&objectPtr, sizeof(T)};
	}
} // namespace Turbo
