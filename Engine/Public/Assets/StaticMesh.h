#pragma once

#include "Assets/AssetManagerHelpers.h"
#include "Core/DataStructures/Handle.h"
#include "Graphics/GraphicsCore.h"

namespace Turbo
{
	struct AccelerationStructure;
	struct Buffer;
	struct FMaterial;

	struct FBounds
	{
		glm::float3 mMin = glm::float3(std::numeric_limits<fp32>::max());
		fp32 mRadius = std::numeric_limits<fp32>::lowest();
		glm::float3 mMax = glm::float3(std::numeric_limits<fp32>::lowest());
		fp32 mRadiusSquared = std::numeric_limits<fp32>::lowest();
	};

	struct FMesh final
	{
		THandle<Buffer> mIndexBuffer = {};
		THandle<Buffer> mPositionBuffer = {};

		THandle<Buffer> mNormalBuffer = {};
		THandle<Buffer> mTangentBuffer = {};
		THandle<Buffer> mUVBuffer = {};
		THandle<Buffer> mColorBuffer = {};

		THandle<AccelerationStructure> mBlas = {};

		FBounds mBounds;

		u32 mVertexCount = 0;

		THandle<FMesh> mHandle;
		FName mName;
		FAssetHash mAssetHash;

		[[nodiscard]] constexpr bool IsValid() const { return mHandle.IsValid(); }
		explicit constexpr operator bool() const { return IsValid(); }
	};

	struct FMeshData final
	{
		DeviceAddress mIndexBuffer = kNullDeviceAddress;
		DeviceAddress mPositionBuffer = kNullDeviceAddress;
		DeviceAddress mNormalBuffer = kNullDeviceAddress;
		DeviceAddress mTangentBuffer = kNullDeviceAddress;
		DeviceAddress mUVBuffer = kNullDeviceAddress;

		u32 mVertexCount = 0;
		u32 mIndex = 0;
	};

} // Turbo
