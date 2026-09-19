#include "Graphics/FrameGraph/RenderGraph.h"

#include "CommonMacros.h"
#include "Core/DataStructures/Handle.h"
#include "Core/Utils/StringUtils.h"
#include "Graphics/CommandBuffer.h"
#include "Graphics/Debug.h"
#include "Graphics/Enums.h"
#include "Graphics/GPUDevice.h"
#include "Graphics/FrameGraph/RenderGraphHelpers.h"
#include "Graphics/GraphicsCore.h"
#include "Graphics/ResourceBuilders.h"
#include "Graphics/Resources.h"
#include "ProfilingMacros.h"
#include "TurboLog.h"

namespace Turbo
{
	FRGResourceHandle FRGPassInfo::ReadTexture(FRGResourceHandle texture)
	{
		TURBO_CHECK(texture.IsValid())
		TURBO_CHECK(texture.GetType() == ERGResourceType::Texture)
		TURBO_CHECK_SLOW(std::ranges::find(mTextureReads, texture) == mTextureReads.end())
		mTextureReads.emplace_back(texture);
		return texture;
	}

	FRGResourceHandle FRGPassInfo::WriteTexture(FRGResourceHandle texture)
	{
		TURBO_CHECK(texture.IsValid())
		TURBO_CHECK(texture.GetType() == ERGResourceType::Texture)
		TURBO_CHECK_SLOW(std::ranges::find(mTextureWrites, texture) == mTextureWrites.end())
		mTextureWrites.emplace_back(texture);
		return texture;
	}

	FRGResourceHandle FRGPassInfo::ReadBuffer(FRGResourceHandle buffer)
	{
		TURBO_CHECK(buffer.IsValid())
		TURBO_CHECK(buffer.GetType() == ERGResourceType::Buffer)
		TURBO_CHECK_SLOW(std::ranges::find(mBufferReads, buffer) == mBufferReads.end())
		mBufferReads.emplace_back(buffer);
		return buffer;
	}

	FRGResourceHandle FRGPassInfo::WriteBuffer(FRGResourceHandle buffer)
	{
		TURBO_CHECK(buffer.IsValid())
		TURBO_CHECK(buffer.GetType() == ERGResourceType::Buffer)
		TURBO_CHECK_SLOW(std::ranges::find(mBufferWrites, buffer) == mBufferWrites.end())
		mBufferWrites.emplace_back(buffer);
		return buffer;
	}

	void FRGPassInfo::AddAttachment(FRGResourceHandle attachment, u32 attachmentIndex)
	{
		AddAttachment({.mTexture = attachment }, attachmentIndex);
	}

	void FRGPassInfo::AddAttachment(FRGAttachment attachment, u32 attachmentIndex)
	{
		TURBO_CHECK(attachmentIndex < kMaxColorAttachments);
		TURBO_CHECK(mColorAttachments[attachmentIndex].IsValid() == false)

		WriteTexture(attachment.mTexture);
		if (attachment.mResolveTexture.IsValid())
		{
			WriteTexture(attachment.mResolveTexture);
		}

		mColorAttachments[attachmentIndex] = attachment;
	}

	void FRGPassInfo::SetDepthStencilAttachment(FRGResourceHandle attachment)
	{
		SetDepthStencilAttachment({
			.mTexture = attachment,
			.mClearColor = EClearColor::Zero
		});
	}

	void FRGPassInfo::SetDepthStencilAttachment(FRGAttachment attachment)
	{
		TURBO_CHECK(mDepthStencilAttachment.IsValid() == false)

		WriteTexture(attachment.mTexture);
		if (attachment.mResolveTexture.IsValid())
		{
			WriteTexture(attachment.mResolveTexture);
		}

		mDepthStencilAttachment = attachment;
	}

	FRGPassInitializer::FRGPassInitializer(RenderGraph& graphBuilder, FRGPassInfo& passInfo)
		: mOwner(&graphBuilder)
		, mHandle(passInfo.mHandle)
	{
	}

	FRGPassInitializer::~FRGPassInitializer()
	{
		const FRGPassInfo& pass = Get();

		TURBO_CHECK(pass.mPassType != EPassType::Undefined)
		TURBO_CHECK_MSG(pass.mExecutePass.IsBound(), "{}: Execute delegate is not bound", pass.mName)
	}

	FRGPassInfo& FRGPassInitializer::Get() const
	{
		return mOwner->mRenderPasses[mHandle.mIndex];
	}

	FRGPassInfo* FRGPassInitializer::operator->()
	{
		return &mOwner->mRenderPasses[mHandle.mIndex];
	}

	const FRGPassInfo* FRGPassInitializer::operator->() const
	{
		return &mOwner->mRenderPasses[mHandle.mIndex];
	}

	void RenderGraph::Init(GPUDevice* gpu)
	{
		TURBO_LOG(LogRenderGraph, Info, "Initialzing RenderGraphBuilder")

		// TODO(SS): Replace with ZII
		new (this) RenderGraph();

		mGPU = gpu;

		const VkDescriptorPoolSize poolSizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 2}};
		const VkDescriptorPoolCreateInfo poolCreateInfo = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
			.pNext = nullptr,

			.maxSets = kMaxDescriptorSets,
			.poolSizeCount = 1,
			.pPoolSizes = poolSizes,
		};

		CHECK_VULKAN(vkCreateDescriptorPool(mGPU->mVkDevice, &poolCreateInfo, nullptr, &mVkDescriptorPool));
		mGPU->SetResourceName(VK_OBJECT_TYPE_DESCRIPTOR_POOL, (u64)mVkDescriptorPool, "RenderGraphPool");

		mDescriptorSetLayout = mGPU->CreateDescriptorSetLayout({
		   .mBindings = {
				{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 0, 1, 0, FName("rgTextureBindingTable")},
				{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, 1, 0, FName("rgBufferBindingTable")},
			},
		   .mName = FName("RenderGraphUniforms"),
		});
		TURBO_CHECK(mDescriptorSetLayout)

		const DescriptorSetLayout* setLayout = mGPU->AccessDescriptorSetLayout(mDescriptorSetLayout);
		TURBO_CHECK(setLayout);

		for (u32 i = 0; i < kMaxFramesInFlight; ++i)
		{
   		/* Create descriptor set per frame in flight */
   		const VkDescriptorSetAllocateInfo allocateInfo = {
   		   .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
   		   .pNext = nullptr,

   			.descriptorPool = mVkDescriptorPool,
   			.descriptorSetCount = 1,
            .pSetLayouts = &setLayout->mVkLayout,
   		};

         TURBO_CHECK(vkAllocateDescriptorSets(mGPU->mVkDevice, &allocateInfo, &mDescriptorSets[i]))

         char name[32];
         StringUtils::SPrintf(InitStringView(name), "RenderGraph_%i", i);
         mGPU->SetResourceName(VK_OBJECT_TYPE_DESCRIPTOR_SET, (u64)mDescriptorSets[i], name);
		}
	}

	void RenderGraph::Shutdown(GPUDevice* gpu)
	{
   	TURBO_LOG(LogRenderGraph, Info, "Destroying RenderGraphBuilder")
      vkDestroyDescriptorPool(gpu->mVkDevice, mVkDescriptorPool, nullptr);
	}

	FRGResourceHandle RenderGraph::CreateTexture(const FRGTextureInfo& textureInfo)
	{
		TURBO_CHECK(textureInfo.IsValid())
		mTextures.push_back(textureInfo);
		return {ERGResourceType::Texture, static_cast<u32>(mTextures.size() - 1)};
	}

	FRGResourceHandle RenderGraph::RegisterExternalTexture(THandle<Texture> texture, ETextureLayout initLayout)
	{
		return RegisterExternalTexture(texture, initLayout, initLayout);
	}

	FRGResourceHandle RenderGraph::RegisterExternalTexture(THandle<Texture> textureHandle, ETextureLayout initLayout, ETextureLayout finalLayout)
	{
		TURBO_CHECK(textureHandle)

		auto findExternalTexturePredicate = [textureHandle](const FRGTextureInfo& textureInfo)
		{
			return textureInfo.mExternalTextureHandle == textureHandle;
		};

		// Check is texture is registered, if yes return it.
		for (u32 textureIndex = 0; textureIndex < mTextures.size(); ++textureIndex)
		{
		   if (mTextures[textureIndex].mExternalTextureHandle == textureHandle)
			{
				return {ERGResourceType::Texture, textureIndex, true};
			}
		}

		const Texture* texture = mGPU->AccessTexture(textureHandle);
		TURBO_CHECK(textureHandle);

		FRGTextureInfo textureInfo = {
			.mWidth = texture->mWidth,
			.mHeight = texture->mHeight,
			.mFormat = texture->mFormat,
			.mFlags =  texture->mFlags,

			.mExternalTextureHandle = textureHandle,
			.mInitialLayout = initLayout,
			.mFinalLayout = finalLayout,

			.mName = texture->mName,
		};

		mTextures.push_back(textureInfo);
		return {ERGResourceType::Texture, static_cast<u32>(mTextures.size()) - 1, true};
	}

	FRGTextureInfo RenderGraph::GetTextureInfo(FRGResourceHandle resourceHandle) const
	{
		TURBO_CHECK(resourceHandle.GetType() == ERGResourceType::Texture && resourceHandle.IsValid())
		return mTextures[resourceHandle.GetIndex()];
	}

	FRGResourceHandle RenderGraph::CreateBuffer(const FRGBufferInfo& bufferInfo)
	{
		TURBO_CHECK(bufferInfo.IsValid())
		mBuffers.push_back(bufferInfo);
		return {ERGResourceType::Buffer, static_cast<u32>(mBuffers.size() - 1)};
	}

	void RenderGraph::QueueBufferUpload(const FRGBufferUpload& bufferUpload)
	{
#if WITH_SLOW_ASSERTIONS
		const FRGBufferInfo& bufferInfo = mBuffers[bufferUpload.mTargetBuffer.GetIndex()];
		TURBO_CHECK(bufferUpload.mDataSize + bufferUpload.mOffset <= bufferInfo.mSize)
		TURBO_CHECK(mAllocator.Contains(bufferUpload.mData, bufferUpload.mDataSize + bufferUpload.mOffset))
#endif // WITH_SLOW_ASSERTIONS

		mQueuedBufferUploads.push_back(bufferUpload);
	}

	std::tuple<FRGResourceHandle, void* /*intermediatePtr */> RenderGraph::CreateAndQueueBufferUpload(const FCreateAndUploadBuffer& createAndUploadBuffer)
	{
		TURBO_CHECK(createAndUploadBuffer.mData)

		FRGResourceHandle result = CreateBuffer(FRGBufferInfo{
			.mSize = createAndUploadBuffer.mSize,
			.mBufferFlags = createAndUploadBuffer.mBufferFlags | EBufferFlags::CreateMapped,
			.mName = createAndUploadBuffer.mName,
		});

		void* data = createAndUploadBuffer.mData;
		if (mAllocator.Contains(createAndUploadBuffer.mData) == false)
		{
			data = mAllocator.Allocate(createAndUploadBuffer.mSize);
			memcpy(data, createAndUploadBuffer.mData, createAndUploadBuffer.mSize);
		}

		QueueBufferUpload(FRGBufferUpload{
			.mTargetBuffer = result,
			.mData = data,
			.mDataSize = createAndUploadBuffer.mSize,
			.mOffset = 0
		});

		return std::make_tuple(result, data);
	}

	FRGBufferInfo RenderGraph::GetBufferInfo(FRGResourceHandle resourceHandle) const
	{
		TURBO_CHECK(resourceHandle.GetType() == ERGResourceType::Buffer && resourceHandle.IsValid())
		TURBO_CHECK(resourceHandle.IsExternal() == false)

		return mBuffers[resourceHandle.GetIndex()];
	}

	FRGResourceHandle RenderGraph::RegisterExternalBuffer(THandle<Buffer> bufferHandle)
	{
		TURBO_CHECK(bufferHandle)

		// Check is buffer is registered, if yes return it.
		for (u32 bufferId = 0; bufferId < mBuffers.size(); ++bufferId)
		{
		   if (mBuffers[bufferId].mExternalBufferHandle == bufferHandle)
			{
				return {ERGResourceType::Buffer, bufferId, true};
			}
		}

		const Buffer* buffer = mGPU->AccessBuffer(bufferHandle);
		TURBO_CHECK(bufferHandle)

		const FRGBufferInfo externalBufferInfo = {
			.mSize = buffer->mDeviceSize,
			.mBufferFlags = buffer->mBufferFlags,
			.mExternalBufferHandle = bufferHandle,
			.mName = buffer->mName,
		};

		mBuffers.push_back(externalBufferInfo);
		return {ERGResourceType::Buffer, static_cast<u32>(mBuffers.size()) - 1, true};
	}

	FRGPassInitializer RenderGraph::AddPass(FName passName, EPassType passType)
	{
		mRenderPasses.emplace_back();
		FRGPassInfo& passInfo = mRenderPasses.back();
		passInfo.mPassType = passType;
		passInfo.mGraphBuilder = this;
		passInfo.mHandle = { .mIndex = static_cast<u16>(mRenderPasses.size() - 1) };
		passInfo.mName = passName;

		return FRGPassInitializer(*this, passInfo);
	}

	constexpr VkAccessFlagBits FindAccessMask(EResourceAccess passType)
	{
		switch (passType)
		{
		case EResourceAccess::Read:
   		return VK_ACCESS_MEMORY_READ_BIT;
		case EResourceAccess::ReadWrite:
			return VkAccessFlagBits(VK_ACCESS_MEMORY_WRITE_BIT | VK_ACCESS_MEMORY_READ_BIT);
		InvalidDefaultCase;
		}

		std::unreachable();
	};

	inline VkPipelineStageFlags2 FindTextureStageMask(EPassType passType)
	{
		switch (passType)
		{
		case EPassType::Undefined:
   		return VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
		case EPassType::Graphics:
			return VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT;
		case EPassType::Compute:
			return VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
		case EPassType::Transfer:
			return VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		InvalidDefaultCase;
		}

		std::unreachable();
	};

	inline VkPipelineStageFlagBits2 FindBufferStageMask(EPassType passType)
	{
		switch (passType)
		{
		case EPassType::Undefined:
			return VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
		case EPassType::Graphics:
   		return VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT;
		case EPassType::Compute:
   		return VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
		case EPassType::Transfer:
   		return VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		InvalidDefaultCase;
		}

		std::unreachable();
	}

	inline void GroupResourcesByUsage(
		const std::vector<FRGResourceHandle>& inReads,
		const std::vector<FRGResourceHandle>& inWrites,
		std::vector<FRGResourceHandle>& outReadOnly,
		std::vector<FRGResourceHandle>& outReadWrite
	)
	{
		TURBO_CHECK(&inReads != &inWrites && &outReadOnly != &outReadWrite);

		outReadWrite = inWrites;
		for (FRGResourceHandle read : inReads)
		{
			if (std::ranges::find(outReadWrite, read) == outReadWrite.end())
			{
				outReadOnly.push_back(read);
			}
		}
	}

	void RenderGraph::CompileTextureSynchronization()
	{
		struct FResourceState
		{
			EPassType mLastUseType = EPassType::Graphics;
			EResourceAccess mAccess = EResourceAccess::ReadWrite;
			ETextureLayout mLayout = ETextureLayout::Undefined;
			VkFormat mFormat = VK_FORMAT_UNDEFINED;
		};

		entt::dense_map<FRGResourceHandle, FResourceState> resourceData;

		// register external resources
		for (u32 textureId = 0; textureId < mTextures.size(); ++textureId)
		{
         const FRGTextureInfo& textureInfo = mTextures[textureId];
			if (textureInfo.mExternalTextureHandle.IsValid())
			{
				FRGResourceHandle resourceHandle(ERGResourceType::Texture, textureId, true);
				resourceData[resourceHandle] = {
					.mLastUseType = EPassType::Undefined,
					.mAccess = EResourceAccess::ReadWrite,
					.mLayout = textureInfo.mInitialLayout,
					.mFormat = textureInfo.mFormat,
				};
			}
		}

		mPerPassTextureBarriers.clear();
		mPerPassTextureBarriers.resize(mRenderPasses.size());

		for (u32 passId = 0; passId < mRenderPasses.size(); ++passId)
		{
			const FRGPassInfo& pass = mRenderPasses[passId];
			TURBO_LOG(LogRenderGraph, Display, "[Compile Texture Syncronization] {}", pass.mName)

			std::vector<FRGTextureMemoryBarrier>& passImageBarriers = mPerPassTextureBarriers[passId];

			std::vector<FRGResourceHandle> readWriteResources = pass.mTextureWrites;
			std::vector<FRGResourceHandle> readOnlyResources;

			GroupResourcesByUsage(
				pass.mTextureReads,
				pass.mTextureWrites,
				readOnlyResources,
				readWriteResources
			);

			for (FRGResourceHandle read : readOnlyResources)
			{
				auto foundSrcData = resourceData.find(read);
				TURBO_CHECK_MSG(foundSrcData != resourceData.end(), "Pass tries to read non existent resource")

				if (FResourceState& srcData = foundSrcData->second;
					srcData.mAccess != EResourceAccess::Read || srcData.mLayout != ETextureLayout::ReadOnly)
				{
					FRGTextureMemoryBarrier& newBarrier = passImageBarriers.emplace_back();
					newBarrier.mTexture = read;
					newBarrier.mOldLayout = srcData.mLayout;
					newBarrier.mNewLayout =
						pass.mPassType == EPassType::Transfer
							? ETextureLayout::TransferSrc
							: ETextureLayout::ReadOnly;

					newBarrier.mSrcStageMask = FindTextureStageMask(srcData.mLastUseType);
					newBarrier.mDstStageMask =
						pass.mPassType == EPassType::Compute
							? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT
							: VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;

					newBarrier.mSrcAccessMask = FindAccessMask(srcData.mAccess);
					newBarrier.mDstAccessMask =
						pass.mPassType == EPassType::Transfer
							? VK_ACCESS_2_TRANSFER_READ_BIT
							: VK_ACCESS_2_SHADER_READ_BIT;

					srcData.mLastUseType = pass.mPassType;
					srcData.mAccess = EResourceAccess::Read;
					srcData.mLayout = ETextureLayout::ReadOnly;

					TURBO_LOG(LogRenderGraph, Display, "[Read Only] {}", GetTextureInfo(read).mName)
				}
			}

			for (FRGResourceHandle write : readWriteResources)
			{
				FRGTextureMemoryBarrier& newBarrier = passImageBarriers.emplace_back();
				newBarrier.mTexture = write;
				newBarrier.mDstAccessMask = FindAccessMask(EResourceAccess::ReadWrite);

				if (auto srcDataIt = resourceData.find(write);
					srcDataIt != resourceData.end())
				{
					newBarrier.mOldLayout = srcDataIt->second.mLayout;
					newBarrier.mSrcAccessMask = FindAccessMask(srcDataIt->second.mAccess);
					newBarrier.mSrcStageMask = FindTextureStageMask(srcDataIt->second.mLastUseType);
				}
				else
				{
					// This pass creates new texture
					newBarrier.mOldLayout = ETextureLayout::Undefined;
					newBarrier.mSrcAccessMask = VK_ACCESS_2_NONE;
					newBarrier.mSrcStageMask = VK_PIPELINE_STAGE_2_NONE;

					resourceData[write] = {
						.mFormat = GetTextureInfo(write).mFormat
					};
				}

				switch (pass.mPassType)
				{
				case EPassType::Graphics:
					newBarrier.mNewLayout =
						pass.mDepthStencilAttachment.mTexture == write
							? ETextureLayout::DepthStencilAttachment
							: ETextureLayout::ColorAttachment;
					break;
				case EPassType::Compute:
					newBarrier.mNewLayout = ETextureLayout::General;
					break;
				case EPassType::Transfer:
					newBarrier.mNewLayout = ETextureLayout::TransferDst;
					break;
				InvalidDefaultCase;
				}

				FResourceState& currentData = resourceData.at(write);
				newBarrier.mDstStageMask = FindTextureStageMask(pass.mPassType);

				TURBO_LOG(LogRenderGraph, Display, "[Read Write] {}", GetTextureInfo(write).mName)


				currentData.mLastUseType = pass.mPassType;
				currentData.mAccess = EResourceAccess::ReadWrite;
				currentData.mLayout = newBarrier.mNewLayout;
			}
		}

		// Add final exterior resources barriers
		for (u32 textureId = 0; textureId < mTextures.size(); ++textureId)
		{
   		const FRGTextureInfo& textureInfo = mTextures[textureId];
         FRGResourceHandle resourceHandle(ERGResourceType::Texture, textureId, true);

         if (textureInfo.mExternalTextureHandle.IsValid())
         {
   			if (auto foundSrcData = resourceData.find(resourceHandle);
   				foundSrcData != resourceData.end())
   			{
   				FResourceState& srcData = foundSrcData->second;

   				// Skip transitions to undefined
   				if (textureInfo.mFinalLayout != ETextureLayout::Undefined)
   				{
      				FRGTextureMemoryBarrier& newBarrier = mExternalTexturesBarriers.emplace_back();
      				newBarrier.mSrcStageMask = FindTextureStageMask(srcData.mLastUseType);
      				newBarrier.mDstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

      				newBarrier.mSrcAccessMask = FindAccessMask(srcData.mAccess);
      				newBarrier.mDstAccessMask = FindAccessMask(EResourceAccess::ReadWrite);

      				newBarrier.mOldLayout = srcData.mLayout;
      				newBarrier.mNewLayout = textureInfo.mFinalLayout;

      				newBarrier.mTexture = resourceHandle;
   				}
   			}
         }
		}
	}

	void RenderGraph::CompileBufferSynchronization()
	{
		struct FResourceState
		{
			EPassType mLastUseType = EPassType::Graphics;
			EResourceAccess mAccess = EResourceAccess::ReadWrite;
		};

		entt::dense_map<FRGResourceHandle, FResourceState> resourceData;

		for (u32 bufferId = 0; bufferId < mBuffers.size(); ++bufferId)
		{
		   const FRGBufferInfo& bufferInfo = mBuffers[bufferId];
			if (bufferInfo.mExternalBufferHandle.IsValid())
			{
   			FRGResourceHandle resourceHandle(ERGResourceType::Buffer, bufferId, true);
   			resourceData[resourceHandle] = {
   				.mLastUseType = EPassType::Undefined,
   				.mAccess = EResourceAccess::ReadWrite,
   			};

			}
		}

		for (const FRGBufferUpload& upload : mQueuedBufferUploads)
		{
			resourceData[upload.mTargetBuffer] = {
				.mLastUseType = EPassType::Undefined,
				.mAccess = EResourceAccess::HostWrite
			};
		}

		mPerPassBufferBarriers.clear();
		mPerPassBufferBarriers.resize(mRenderPasses.size());

		for (u32 passId = 0; passId < mRenderPasses.size(); ++passId)
		{
			const FRGPassInfo& pass = mRenderPasses[passId];

			std::vector<FRGResourceHandle> readWriteResources;
			std::vector<FRGResourceHandle> readOnlyResources;

			GroupResourcesByUsage(
				pass.mBufferReads, pass.mBufferWrites,
				readOnlyResources, readWriteResources
			);

			for (FRGResourceHandle read : readOnlyResources)
			{
				auto foundSrcData = resourceData.find(read);
				TURBO_CHECK_MSG(foundSrcData != resourceData.end(), "Pass tries to read non existent resource");

				if (FResourceState& srcData = foundSrcData->second;
					srcData.mAccess != EResourceAccess::Read && srcData.mAccess != EResourceAccess::HostWrite)
				{
					FRGBufferMemoryBarrier& newBarrier = mPerPassBufferBarriers[passId].emplace_back();
					newBarrier.mBuffer = read;

					newBarrier.mSrcAccessMask = FindAccessMask(EResourceAccess::ReadWrite);
					newBarrier.mDstAccessMask = FindAccessMask(EResourceAccess::Read);

					newBarrier.mSrcStageMask = FindBufferStageMask(srcData.mLastUseType);
					newBarrier.mDstStageMask = FindBufferStageMask(pass.mPassType);

					srcData.mLastUseType = pass.mPassType;
					srcData.mAccess = EResourceAccess::Read;
				}
			}

			for (FRGResourceHandle write : readWriteResources)
			{
				auto srcDataIt = resourceData.find(write);
				if (srcDataIt != resourceData.end() && srcDataIt->second.mAccess == EResourceAccess::HostWrite)
				{
					continue;
				}

				FRGBufferMemoryBarrier& newBarrier = mPerPassBufferBarriers[passId].emplace_back();
				newBarrier.mBuffer = write;
				newBarrier.mDstAccessMask = FindAccessMask(EResourceAccess::ReadWrite);

				if (srcDataIt != resourceData.end())
				{
					newBarrier.mSrcAccessMask = FindAccessMask(srcDataIt->second.mAccess);
					newBarrier.mSrcStageMask = FindBufferStageMask(srcDataIt->second.mLastUseType);
				}
				else
				{
					// This pass creates a new buffer
					newBarrier.mSrcAccessMask = VK_ACCESS_2_NONE;
					newBarrier.mSrcStageMask = VK_PIPELINE_STAGE_2_NONE;

					resourceData[write] = {};
				}

				FResourceState& currentData = resourceData.at(write);
				currentData.mLastUseType = pass.mPassType;
				currentData.mAccess = EResourceAccess::ReadWrite;
			}
		}
	}

	void RenderGraph::Compile()
	{
		TRACE_ZONE_SCOPED()

		CompileTextureSynchronization();
		CompileBufferSynchronization();
	}

   void RenderGraph::Execute(GPUDevice* gpu, CommandBuffer& cmd)
	{
		TRACE_ZONE_SCOPED()
		TURBO_LOG(LogRenderGraph, Display, "Executing render graph");

		const u32 NumTextures = mTextures.size();
		const u32 NumBuffers = mBuffers.size();

		FRenderResources renderResources = {};
		renderResources.mTextures.reserve(NumTextures);
		renderResources.mBuffers.reserve(NumBuffers);

		// Allocate textures
		for (u32 textureId = 0; textureId < mTextures.size(); ++textureId)
		{
			const FRGTextureInfo& textureInfo = mTextures[textureId];

			if (textureInfo.mExternalTextureHandle.IsValid())
			{
   			TURBO_LOG(LogRenderGraph, Display, "Registering external texture: {}", textureInfo.mName);

   			const THandle<Texture> texture = textureInfo.mExternalTextureHandle;
   			TURBO_CHECK(texture)

   			renderResources.mTextures.push_back(texture);
			}
			else
			{
   			TURBO_LOG(LogRenderGraph, Display, "Allocating texture: {}", textureInfo.mName);

   			TextureBuilder builder = {
   				.mWidth = textureInfo.mWidth,
   				.mHeight = textureInfo.mHeight,
   				.mFlags = textureInfo.mFlags,
   				.mFormat = textureInfo.mFormat,
   				.mType = ETextureType::Texture2D,
   				.mName = textureInfo.mName
   			};

   			const THandle<Texture> texture = gpu->CreateTexture(builder);
   			TURBO_CHECK(texture)

   			renderResources.mTextures.push_back(texture);
			}
		}

		// Allocate buffers
		for (u32 bufferId = 0; bufferId < mBuffers.size(); ++bufferId)
		{
			const FRGBufferInfo bufferInfo = mBuffers[bufferId];

			if (bufferInfo.mExternalBufferHandle.IsValid())
			{
   			TURBO_LOG(LogRenderGraph, Display, "Registering external buffer: {}", bufferInfo.mName);

   			const THandle<Buffer> buffer = bufferInfo.mExternalBufferHandle;
   			TURBO_CHECK(buffer)

   			renderResources.mBuffers.push_back(buffer);
			}
			else
			{
   			TURBO_LOG(LogRenderGraph, Display, "Allocating buffer: {}", bufferInfo.mName);

   			BufferBuilder builder = {
   				.mBufferFlags = bufferInfo.mBufferFlags,
   				.mSize = bufferInfo.mSize,
   				.mName = bufferInfo.mName
   			};

   			const FRGResourceHandle handle(ERGResourceType::Buffer, bufferId, false);
   			const THandle<Buffer> buffer = gpu->CreateBuffer(builder);
   			TURBO_CHECK(buffer)

   			renderResources.mBuffers.push_back(buffer);
			}
		}

		// Upload buffers
		for (FRGBufferUpload& bufferUpload : mQueuedBufferUploads)
		{
   		TURBO_LOG(LogRenderGraph, Display, "Uploading data to \"{}\" buffer", mBuffers[bufferUpload.mTargetBuffer.GetIndex()].mName);

			const Buffer* buffer = gpu->AccessBuffer(renderResources.GetBuffer(bufferUpload.mTargetBuffer));
			std::memcpy(
				static_cast<ByteType*>(buffer->mMappedAddress) + bufferUpload.mOffset,
				bufferUpload.mData,
				bufferUpload.mDataSize
			);
		}

		// Create and fill descriptor set
		{
         TRACE_ZONE_SCOPED_N("Create render graph's descriptor set")

		   /* Create buffer address table */
			static const FName bufferAddressTableName("BufferAddressTable");
			const THandle<Buffer> bufferAddressTableHandle = gpu->CreateBuffer({
				.mBufferFlags = (EBufferFlags::UniformBuffer | EBufferFlags::CreateMapped),
				.mSize = kBufferAddressTableSize * sizeof(DeviceAddress),
				.mName = bufferAddressTableName,
			});
			const Buffer* bufferAddressTable = gpu->AccessBuffer(bufferAddressTableHandle);
			DeviceAddress* batMappedAddress = reinterpret_cast<DeviceAddress*>(bufferAddressTable->mMappedAddress);

			for (u32 bufferId = 0; bufferId < renderResources.mBuffers.size(); ++bufferId)
			{
   			const Buffer* buffer = gpu->AccessBuffer(renderResources.mBuffers[bufferId]);
            TURBO_CHECK(buffer)

            batMappedAddress[bufferId] = buffer->mDeviceAddress;
			}

         /* Create texture index table */
         static const FName textureIndexTableName("TextureIndexTable");
         const THandle<Buffer> textureIndexTableHandle = gpu->CreateBuffer({
            .mBufferFlags = EBufferFlags::UniformBuffer | EBufferFlags::CreateMapped,
            .mSize = kTextureBindingTableSize * sizeof(FHandle::IndexType),
            .mName = textureIndexTableName,
         });
         const Buffer* textureIndexTable = gpu->AccessBuffer(textureIndexTableHandle);
         FHandle::IndexType* titMappedAddress = reinterpret_cast<FHandle::IndexType*>(textureIndexTable->mMappedAddress);

         for (u32 textureId = 0; textureId < renderResources.mTextures.size(); ++textureId)
			{
				titMappedAddress[textureId] = renderResources.mTextures[textureId].GetIndex();
			}

			renderResources.mDescriptorSet = mDescriptorSets[gpu->mFrameInFlight];

			// TODO(SS): Replace with Descriptor buffer
			VkWriteDescriptorSet writeSets[2];
			Memory::MemZero(writeSets, sizeof(writeSets));

			VkWriteDescriptorSet& batWrite = writeSets[0];
			batWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			batWrite.pNext = nullptr;
			batWrite.dstSet = renderResources.mDescriptorSet;
			batWrite.descriptorCount = 1;
			batWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			batWrite.dstBinding = 0;
			VkDescriptorBufferInfo batBufferInfo = {
				.buffer = bufferAddressTable->mVkBuffer,
				.offset = 0,
				.range = VK_WHOLE_SIZE,
			};
			batWrite.pBufferInfo = &batBufferInfo;

			VkWriteDescriptorSet& titWrite = writeSets[1];
			titWrite.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			titWrite.pNext = nullptr;
			titWrite.dstSet = renderResources.mDescriptorSet;
			titWrite.descriptorCount = 1;
			titWrite.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
			titWrite.dstBinding = 1;
			VkDescriptorBufferInfo titBufferInfo = {
			   .buffer = textureIndexTable->mVkBuffer,
				.offset = 0,
				.range = VK_WHOLE_SIZE,
			};
			titWrite.pBufferInfo = &titBufferInfo;

			vkUpdateDescriptorSets(gpu->mVkDevice, 2, writeSets, 0, nullptr);

			// Destroy buffers at the end of the frame.
			gpu->DestroyBuffer(bufferAddressTableHandle);
			gpu->DestroyBuffer(textureIndexTableHandle);
		}

		for (u32 passId = 0; passId < mRenderPasses.size(); ++passId)
		{
			const FRGPassInfo& pass = mRenderPasses[passId];
			DEBUG_LABEL_REGION(cmd, pass.mName.ToCString());

			TURBO_LOG(LogRenderGraph, Display, "Begin render pass: {}", pass.mName);

			// Add a barrier
			FRGPassTextureBarriers& passImageBarriers = mPerPassTextureBarriers[passId];

			// TODO(SS): Replace with arena
			std::vector<VkImageMemoryBarrier2> imageBarriers;
			imageBarriers.reserve(passImageBarriers.size());

			for (const FRGTextureMemoryBarrier& rgBarrier : passImageBarriers)
			{
				THandle<Texture> textureHandle = renderResources.GetTexture(rgBarrier.mTexture);
				imageBarriers.push_back(rgBarrier.ToVkImageBarrier(gpu, textureHandle));
			}

			FRGPassBufferBarriers& passBufferBarriers = mPerPassBufferBarriers[passId];

			std::vector<VkBufferMemoryBarrier2> bufferBarriers;
			bufferBarriers.reserve(mPerPassBufferBarriers[passId].size());

			for (const FRGBufferMemoryBarrier& rgBarrier : passBufferBarriers)
			{
				THandle<Buffer> bufferHandle = renderResources.GetBuffer(rgBarrier.mBuffer);
				bufferBarriers.push_back(rgBarrier.ToVkBufferBarrier(gpu, bufferHandle));

				TURBO_LOG(LogRenderGraph, Display, "[Buffer Barrier] Buffer: {}", gpu->AccessBuffer(bufferHandle)->mName);
			}

			VkDependencyInfo dependencyInfo = {
				.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
				.pNext = nullptr,
				.bufferMemoryBarrierCount = SafeTrunc<u32>(bufferBarriers.size()),
				.pBufferMemoryBarriers = bufferBarriers.data(),
				.imageMemoryBarrierCount = SafeTrunc<u32>(imageBarriers.size()),
				.pImageMemoryBarriers = imageBarriers.data(),
			};

			vkCmdPipelineBarrier2(cmd.mVkCommandBuffer, &dependencyInfo);

			if (pass.mPassType == EPassType::Graphics)
			{
				RenderingAttachments renderingAttachments;

				// Bind color attachments
				for (u32 attachmentId = 0; attachmentId < kMaxColorAttachments; ++attachmentId)
				{
					if (pass.mColorAttachments[attachmentId].IsValid())
					{
						const FRGAttachment attachment = pass.mColorAttachments[attachmentId];

						Attachment attachmentInfo = {
							.mTexture = renderResources.GetTexture(attachment.mTexture),
							.mLoadOp = attachment.mLoadOp,
							.mStoreOp = attachment.mStoreOp,
							.mClearColor = attachment.mClearColor,
						};

						renderingAttachments.AddColorAttachment(attachmentInfo);

						TURBO_LOG(
							LogRenderGraph, Display, "[GraphicsPass] Bind {} as color attachment {}",
							gpu->AccessTexture(renderResources.GetTexture(attachment.mTexture))->mName,
							attachmentId
						);
					}
				}

				// Bind depth stencil attachment (if valid)
				if (pass.mDepthStencilAttachment.IsValid())
				{
					const FRGAttachment& attachment = pass.mDepthStencilAttachment;

					Attachment attachmentInfo = {
						.mTexture = renderResources.GetTexture(attachment.mTexture),
						.mLoadOp = attachment.mLoadOp,
						.mStoreOp = attachment.mStoreOp,
						.mClearColor = attachment.mClearColor,
					};

					renderingAttachments.SetDepthAttachment(attachmentInfo);

					TURBO_LOG(
						LogRenderGraph, Display, "[GraphicsPass] Bind {} as depth attachment",
						gpu->AccessTexture(renderResources.GetTexture(pass.mDepthStencilAttachment.mTexture))->mName
					);
				}

				const FRGResourceHandle mainTextureHandle =
					pass.mColorAttachments[0].IsValid()
						? pass.mColorAttachments[0].mTexture
						: pass.mDepthStencilAttachment.mTexture;

				TURBO_CHECK(mainTextureHandle.IsValid())

				const FRGTextureInfo& textureInfo = mTextures[mainTextureHandle.GetIndex()];
				const glm::ivec2 outputSize = glm::ivec2(textureInfo.mWidth, textureInfo.mHeight);

				cmd.BeginRendering(renderingAttachments);
				cmd.SetViewport(FViewport::FromSize(outputSize));
				cmd.SetScissor(FRect2DInt::FromSize(outputSize));

				TURBO_LOG(LogRenderGraph, Display, "[GraphicsPass] Begin rendering. Viewport: {} Scissors: {}", outputSize, outputSize);
			}

			TURBO_CHECK(pass.mExecutePass.IsBound());

			TURBO_LOG(LogRenderGraph, Display, "Execute: {}", pass.mName);
			pass.mExecutePass.Execute(mGPU, cmd, renderResources);

			if (pass.mPassType == EPassType::Graphics)
			{
				TURBO_LOG(LogRenderGraph, Display, "[GraphicsPass] End rendering.");
				cmd.EndRendering();
			}

		}

		// Destroy resources
		// Destroy textures
		for (u32 textureId = 0; textureId < mTextures.size(); ++textureId)
		{
         const FRGTextureInfo& textureInfo = mTextures[textureId];
         if (textureInfo.mExternalTextureHandle.IsValid() == false)
         {
            THandle<Texture> textureHandle = renderResources.mTextures[textureId];
            TURBO_LOG(LogRenderGraph, Display, "Destroying texture: {}", gpu->AccessTexture(textureHandle)->mName);
   			gpu->DestroyTexture(textureHandle);
         }
		}

		// Destroy buffers
		for (u32 bufferId = 0; bufferId < mBuffers.size(); ++bufferId)
		{
		   const FRGBufferInfo& bufferInfo = mBuffers[bufferId];
			if (bufferInfo.mExternalBufferHandle.IsValid() == false)
			{
            THandle<Buffer> bufferHandle = renderResources.mBuffers[bufferId];
            TURBO_LOG(LogRenderGraph, Display, "Destroying buffer: {}", gpu->AccessBuffer(bufferHandle)->mName);

            gpu->DestroyBuffer(bufferHandle);
			}
		}

		TURBO_LOG(LogRenderGraph, Display, "Final external resources barrier.");

		// Transition external textures to their target layouts
		std::vector<VkImageMemoryBarrier2> imageBarriers;
		imageBarriers.reserve(mExternalTexturesBarriers.size());

		for (const FRGTextureMemoryBarrier& rgBarrier : mExternalTexturesBarriers)
		{
			const THandle<Texture> textureHandle = renderResources.GetTexture(rgBarrier.mTexture);
			imageBarriers.push_back(rgBarrier.ToVkImageBarrier(gpu, textureHandle));
		}

		VkDependencyInfo dependencyInfo = {
		   .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO,
			.pNext = nullptr,
			.imageMemoryBarrierCount = SafeTrunc<u32>(imageBarriers.size()),
			.pImageMemoryBarriers = imageBarriers.data(),
		};

		vkCmdPipelineBarrier2(cmd.mVkCommandBuffer, &dependencyInfo);
	}

	void RenderGraph::Reset()
	{
		mRenderPasses.clear();
		mPerPassTextureBarriers.clear();
		mExternalTexturesBarriers.clear();

		mTextures.clear();
		mBuffers.clear();
		mQueuedBufferUploads.clear();

		mAllocator.Clear();
	}
} // Turbo
