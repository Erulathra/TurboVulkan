#include "Core/DataStructures/ArrayView.h"

namespace Turbo::Algo
{
	/* Arrays */
	template <typename T, typename Function>
	i64 FindFirstByPredicate(TArrayView<T> array, Function func)
	{
		for (u32 i = 0; i < array.mSize; ++i)
		{
			if (Invoke(func, array) == true)
			{
				return i;
			}
		}

		return INDEX_NONE;
	}

	template <typename T>
	i64 FindFirst(TArrayView<T> array, T value)
	{
		for (u32 i = 0; i < array.mSize; ++i)
		{
			if (array[i] == value)
			{
				return i;
			}
		}

		return INDEX_NONE;
	}

	template <typename T, typename Function>
	bool ContainsByPredicate(TArrayView<T> array, Function func)
	{
	   return FindFirst(array, func) != INDEX_NONE;
	}

	template <typename T>
	bool Contains(TArrayView<T> array, T value)
	{
	   return FindFirst(array, value) != INDEX_NONE;
	}
} // namespace Turbo
