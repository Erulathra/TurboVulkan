#pragma once

// MATH
#define TURBO_SMALL_NUMBER 1e-4
#define TURBO_VERY_SMALL_NUMBER 1e-8

// TODO(SS): Replace std::math with intristics

namespace Turbo
{
   template <typename T>
   concept RealType = (std::is_floating_point_v<T>);

   template <typename T>
   concept IntegerType = (std::is_integral_v<T>);

   namespace Math
   {
	   template <typename T>
	   inline T Min(T A, T B) { return A < B ? A : B; }

	   template <typename T>
	   inline T Max(T A, T B) { return A > B ? A : B; }

		inline fp32 Ceil(fp32 value) { return ceilf(value); }
		inline fp32 Floor(fp32 value) { return floorf(value); }
		inline fp32 Round(fp32 value) { return roundf(value); }

		inline fp64 Ceil(fp64 value) { return ceil(value); }
		inline fp64 Floor(fp64 value) { return floor(value); }
		inline fp64 Round(fp64 value) { return round(value); }

		template<IntegerType T>
		inline T CeilToInt(fp32 value) { return (T)Ceil(value); }
		template<IntegerType T>
		inline T FloorToInt(fp32 value) { return (T)Floor(value); }
		template<IntegerType T>
		inline T RoundToInt(fp32 value) { return (T)Round(value); }

		template<IntegerType T>
		inline T CeilToInt(fp64 value) { return (T)Ceil(value); }
		template<IntegerType T>
		inline T FloorToInt(fp64 value) { return (T)Floor(value); }
		template<IntegerType T>
		inline T RoundToInt(fp64 value) { return (T)Round(value); }

	   template <RealType T>
	   inline bool NearlyEqual(const T& lhs, const T& rhs, const T& epsilon = static_cast<T>(TURBO_VERY_SMALL_NUMBER))
	   {
		   return glm::epsilonEqual(lhs, rhs, epsilon);
	   }

	   template <RealType T>
	   inline bool NearlyZero(const T& lhs, const T& epsilon = static_cast<T>(TURBO_VERY_SMALL_NUMBER))
	   {
		   return glm::epsilonEqual(lhs, static_cast<T>(0), epsilon);
	   }

	   template <typename T>
	   inline T DivideAndRoundUp(T lhs, T rhs)
	   {
		   return glm::ceil(static_cast<fp32>(lhs) / rhs);
	   }

	   template <>
	   inline glm::uint3 DivideAndRoundUp<glm::uint3>(glm::uint3 lhs, glm::uint3 rhs)
	   {
		   return {DivideAndRoundUp(lhs.x, rhs.x), DivideAndRoundUp(lhs.y, rhs.y), DivideAndRoundUp(lhs.z, rhs.z)};
	   }

		/* Bit operations */
		inline u32 CountTrailingZeros(u32 value)
		{
		   return std::countr_zero(value);
		}

		inline u32 CountLeadingZeros(u32 value)
		{
		   return std::countl_zero(value);
		}

		inline u32 CountTrailingOnes(u32 value)
		{
		   return std::countr_zero(~value);
		}

		inline u32 CountLeadingOnes(u32 value)
		{
		   return std::countl_zero(~value);
		}

	   template <typename T>
	   inline T SafeNormal(T value)
	   {
		   if (glm::length(value) < TURBO_SMALL_NUMBER)
		   {
			   return T(0.f);
		   }

		   return glm::normalize(value);
	   }

	   template <RealType T>
	   T NormalizeAngle(T radians)
	   {
		   constexpr T TwoPi = glm::two_pi<T>();

		   radians = glm::mod<T>(radians, TwoPi);
		   if (radians < 0.f)
		   {
			   radians += TwoPi;
		   }

		   return radians;
	   }

	   template <typename T>
		   requires std::is_integral_v<T>
	   T Modulo(T a, T b)
	   {
		   const T result = a - ((a / b) * b);
		   return result >= 0 ? result : result + b;
	   }
   }; // namespace Math

	template <>
	inline glm::int3 Math::DivideAndRoundUp(glm::int3 lhs, glm::int3 rhs)
	{
		return glm::int3(glm::ceil(glm::float3(lhs) / glm::float3(rhs)));
	}

	/* Safe truncate overloads */
	template <typename DstT, typename SrcT>
      requires std::is_integral_v<SrcT> && std::is_integral_v<DstT>
   DstT SafeTrunc(SrcT x)
   {
      TURBO_CHECK(x < std::numeric_limits<DstT>::max())
      if constexpr (std::is_unsigned_v<DstT>)
      {
	      TURBO_CHECK(x >= 0)
      }

      return static_cast<DstT>(x);
   }
} // Turbo

template <i32 L, typename T>
struct fmt::formatter<glm::vec<L, T>> : fmt::formatter<std::string>
{
	auto format(const glm::vec<L, T>& vector, format_context& ctx) const
	{
		std::stringstream resultStream;
		resultStream << '(';
		for (int componentIndex = 0; componentIndex < vector.length() - 1; ++componentIndex)
		{
			resultStream << vector[componentIndex] << ", ";
		}
		resultStream << vector[vector.length() - 1] << ")";

		return formatter<std::string>::format(resultStream.str(), ctx);
	}
};

template<u32 columns, u32 rows, typename T, glm::qualifier Q>
struct fmt::formatter<glm::mat<columns, rows, T, Q>> : fmt::formatter<std::string>
{
	auto format(const glm::mat<columns, rows, T, Q>& matrix, format_context& ctx) const
	{
		std::stringstream resultStream;
		resultStream << '{';
		for (u32 column = 0; column < matrix.length() - 1; ++column)
		{
			resultStream << fmt::format("{}", matrix[column]) << ", \n";
		}
		resultStream << fmt::format("{}", matrix[matrix.length() - 1]) << "}";

		return formatter<std::string>::format(resultStream.str(), ctx);
	}
};

// Transform formatter
template<>
struct fmt::formatter<Turbo::FTransform> : fmt::formatter<std::string>
{
	auto format(const Turbo::FTransform& transform, format_context& ctx) const
	{
		const glm::float3 eulerRotation = glm::degrees(glm::eulerAngles(transform.mRotation));
		return format_to(ctx.out(), "{{T: {} R: {} S:{}}}", transform.mPosition, eulerRotation, transform.mScale);
	}
};
