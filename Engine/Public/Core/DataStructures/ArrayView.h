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

		/* Constructors */
		TArrayView(T* begin, SizeType size)
			: mBegin(begin)
			, mSize(size)
		{
		}

		/* Methods */
		T* Data() { return mBegin; }
		SizeType Size() { return mSize; }

		/* Operators */
		T& operator[](SizeType index)
		{
			TURBO_CHECK(index > 0 && index < mSize)
			return mBegin + index;
		}

		const T& operator[](SizeType index) const
		{
			TURBO_CHECK(index > 0 && index < mSize)
			return mBegin + index;
		}

		/* Iterators */
		Iterator begin() { return mBegin; }
		Iterator end() { return mBegin + mSize; }
	};

} // namespace Turbo
