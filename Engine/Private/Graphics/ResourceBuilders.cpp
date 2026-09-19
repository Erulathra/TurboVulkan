#include "Graphics/ResourceBuilders.h"

constexpr VkDescriptorType kSupportedDescriptors[] = {
   VK_DESCRIPTOR_TYPE_SAMPLER,
   VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,
   VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
   VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
   VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
};

Turbo::BufferBuilder Turbo::BufferBuilder::CreateStagingBuffer(const void* data, u32 size)
{
	static const FName kStagingBufferName("Staging");
	return {
	   .mBufferFlags = EBufferFlags::CreateMapped | EBufferFlags::TransferSrc,
		.mSize = size,
		.mInitialData = data,
		.mName = kStagingBufferName,
	};
}

Turbo::BufferBuilder Turbo::BufferBuilder::CreateStagingBuffer(u32 size)
{
	return CreateStagingBuffer(nullptr, size);
}

Turbo::BufferBuilder Turbo::BufferBuilder::CreateStagingBuffer(TArrayView<ByteType> data)
{
	return CreateStagingBuffer(data.Data(), data.Size());
}

Turbo::BufferBuilder Turbo::BufferBuilder::CreateScratchBuffer(u32 size)
{
	static const FName kStagingBufferName("Scratch");

	return {
		.mBufferFlags = EBufferFlags::AccelerationStructureStorage | EBufferFlags::AccelerationStructureInput
		              | EBufferFlags::TransferSrc | EBufferFlags::StorageBuffer,
		.mSize = size,
		.mName = kStagingBufferName
	};
}
