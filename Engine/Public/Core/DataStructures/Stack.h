#pragma once

namespace Turbo
{
	template <typename T, u32 capacity>
	struct TStaticStack
	{
		using Iterator = T*;

		T mData[capacity];
		u32 mSize;

		TStaticStack()
			: mSize(0)
		{
		}

		constexpr TStaticStack(std::initializer_list<T>&& initializerList)
		{
			TURBO_CHECK(initializerList.size() <= capacity)

			mSize = initializerList.size();
			u32 i = 0;
			for (const T& element : initializerList)
			{
				mData[i] = element;
				++i;
			}
		}

		constexpr TStaticStack& operator=(std::initializer_list<T>&& initializerList)
		{
			TURBO_CHECK(initializerList.size() <= capacity)

			mSize = initializerList.size();
			u32 i = 0;
			for (const T& element : initializerList)
			{
				mData[i] = element;
				++i;
			}

			return *this;
		}

		template <typename... Args>
		u32 Emplace(Args&&... args)
		{
			TURBO_CHECK(mSize + 1 < capacity)
			++mSize;

			new (mData[mSize - 1]) T(Forward<Args>(args)...);
			return mSize - 1;
		}

		T& Push(const T& newElement)
		{
			TURBO_CHECK(mSize + 1 < capacity)
			++mSize;

			mData[mSize - 1] = newElement;

			return mData[mSize - 1];
		}

		T& Push()
		{
			TURBO_CHECK(mSize + 1 < capacity)
			++mSize;

			return mData[mSize - 1];
		}

		void Pop()
		{
			TURBO_CHECK(mSize - 1 > 0)
			--mSize;
		}

		void Empty() { mSize = 0; }

		bool IsEmpty() { return mSize == 0; }

		/* Operators */
		T& operator[](u32 index)
		{
		   TURBO_CHECK(index < mSize)
			return mData[index];
		}

		const T& operator[](u32 index) const
		{
		   TURBO_CHECK(index < mSize)
			return mData[index];
		}

		/* Iterators () */
		Iterator begin() { return mData; }
		Iterator end() { return mData + mSize; }
	};
} // namespace Turbo
