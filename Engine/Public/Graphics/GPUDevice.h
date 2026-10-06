#pragma once

#include "CommandBuffer.h"
#include "CommonTypeDefs.h"
#include "Core/DataStructures/BitArray.h"
#include "Core/DataStructures/Handle.h"
#include "Core/Delegate.h"
#include "Graphics/GraphicsCore.h"
#include "Layers/Event.h"
#include "Resources.h"

#include "ResourceBuilders.h"
#include "Core/DataStructures/GenPool.h"
#include "Graphics/Resources.h"

DECLARE_LOG_CATEGORY(LogGPUDevice, Info, Display)

namespace Turbo
{
	struct Window;
	struct Engine;
	struct ShaderCompiler;
	struct GPUDevice;

	DECLARE_MULTICAST_DELEGATE(OnDestroyEvent);

	struct DestroyQueue
	{
		TStaticStack<THandle<Buffer>, kBufferPoolSize> mBuffersToDestroy;
		TStaticStack<THandle<Texture>, kTexturePoolSize> mTexturesToDestroy;
		TStaticStack<THandle<Sampler>, kSamplerPoolSize> mSamplersToDestroy;
		TStaticStack<THandle<Pipeline>, kPipelinePoolSize> mPipelinesToDestroy;
		TStaticStack<THandle<DescriptorSetLayout>, kDescriptorSetLayoutPoolSize> mDescriptorSetLayoutsToDestroy;
		TStaticStack<THandle<AccelerationStructure>, kAccelerationStructuresPoolSize> mAccelerationStructuresToDestroy;
		TStaticStack<VkShaderModule, kPipelinePoolSize * kMaxShaderStages> mShaderStagesToDestroy;

		OnDestroyEvent delegate;
	};

	struct FrameInFlight
	{
		VkFence mCommandBufferFence = nullptr;
		VkSemaphore mImageSemaphore = nullptr;
		VkCommandPool mVkCommandPool;

		CommandBuffer mCmd;

		DestroyQueue mDestroyQueue;
	};

	struct GPUDevice
	{
		DELETE_COPY(GPUDevice);

		/* Resource pools */
		TGenPool<Buffer, kBufferPoolSize> mBufferPool;
		TGenPool<Texture, kTexturePoolSize> mTexturePool;
		TGenPool<Sampler, kSamplerPoolSize> mSamplerPool;
		TGenPool<DescriptorSetLayout, kDescriptorSetLayoutPoolSize> mDescriptorSetLayoutPool;
		TGenPool<AccelerationStructure, kAccelerationStructuresPoolSize> mAccelerationStructurePool;

		// NOTE(SS): indexes are correlated with pipeline pool
		TGenPool<Pipeline, kPipelinePoolSize> mPipelinePool;
		ShaderState mShaderStates[kPipelinePoolSize];
		PipelineBuilder mCachedPipelineBuilders[kPipelinePoolSize];

		/* Bindless resources */
		struct
		{
			THandle<DescriptorSetLayout> mLayout;
			VkDescriptorPool mVkPool;
			VkDescriptorSet mVkSet;
			TStaticStack<BindlessResourceUpdateRequest, kTexturePoolSize> mResourcesToUpdate;
			BitArray mTLASBindingSlots;
		} mBindlessResources;

		/* Render graph resources */
		struct
		{
			THandle<DescriptorSetLayout> mLayout = {};
			VkDescriptorPool mVkPool = {};
			VkDescriptorSet mSets[kMaxFramesInFlight] = {};
		} mRenderGraphResources;

		/* Vulkan handles */
		VkInstance mVkInstance = nullptr;
		VkPhysicalDevice mVkPhysicalDevice = nullptr;
		VkDevice mVkDevice = nullptr;
		VkQueue mVkGraphicsQueue = nullptr;
		u32 mVkGraphicsQueueFamilyIndex = std::numeric_limits<u32>::max();

		VmaAllocator mVmaAllocator = nullptr;

		/** Swapchain */
		VkSwapchainKHR mVkSwapchain = nullptr;
		VkSurfaceKHR mVkWindowSurface = nullptr;
		VkSurfaceFormatKHR mVkSurfaceFormat = {};
		VkPresentModeKHR mPresentMode = {};

		THandle<Texture> mSwapChainImages[kMaxFramesInFlight];
		VkSemaphore mSubmitSemaphores[kMaxFramesInFlight];
		glm::uint2 mFramebufferSize = glm::uint2(0);
		u32 mNumSwapChainImages = 0;
		u32 mCurrentSwapchainImageIndex = U32_MAX;

		bool mbRequestedSwapchainResize = false;

		/** Frame handing */
		FrameInFlight mFramesInFlightData[kMaxFramesInFlight];
		u32 mFrameInFlight = 0;
		u32 mNumRenderedFrames = 0;

		/** TODO: move me to better category */
		bool mbVSync = false;

		/** Immediate commands */
		VkFence mImmediateCommandsFence;
		VkCommandPool mImmediateCommandsPool;
		CommandBuffer mImmediateCommandsBuffer;

		/** Profiling */
		FTraceGPUCtx mTraceGpuCtx = nullptr;

		/** PhysicalDevice info */
		VkPhysicalDeviceProperties2 mVkPhysicalDeviceProperties = {};
		VkPhysicalDeviceRayTracingPipelinePropertiesKHR mVkRayTracingProperties = {};
		VkPhysicalDeviceAccelerationStructurePropertiesKHR mVkAccelerationStructureProperties = {};

		/** Other */
		ShaderCompiler* mShaderComplier;

		VkDebugUtilsMessengerEXT mVkDebugUtilsMessenger;

		// TODO(SS): DELETE THIS
		GPUDevice() = default;

		/** Engine service interface */

		void Init(Engine* engine);
		void Shutdown(Engine* engine);
		void HandleEvent(FEventBase& event);

		/** Rendering interface */
		bool BeginFrame(Engine* engine);
		bool PresentFrame();

		CommandBuffer* GetMainCommandBuffer() { return &mFramesInFlightData[mFrameInFlight].mCmd; }
		THandle<Texture> GetPresentImage() { return mSwapChainImages[mCurrentSwapchainImageIndex]; }
		DestroyQueue* GetDestroyQueue() { return &mFramesInFlightData[mFrameInFlight].mDestroyQueue; }
		FrameInFlight* GetFrameData() { return &mFramesInFlightData[mFrameInFlight]; }

		/* Immediate submit */
		template<typename Function>
		void ImmediateSubmit(Function function)
		{
		   ImmediateSubmitBegin();
			Invoke(function, &mImmediateCommandsBuffer);
			ImmediateSubmitEnd();
		}
		void ImmediateSubmitBegin();
		void ImmediateSubmitEnd();

		void SubmitMainCommandBufferAndWaitIdle();
		void WaitIdle() const;

		void RequestSwapChainResize() { mbRequestedSwapchainResize = true; }
		void RecreatePipelines();

		/** Resource accessors */
		[[nodiscard]] Buffer* AccessBuffer(THandle<Buffer> handle) { return mBufferPool.Get(handle); }
		[[nodiscard]] Texture* AccessTexture(THandle<Texture> handle) { return mTexturePool.Get(handle); }
		[[nodiscard]] Sampler* AccessSampler(THandle<Sampler> handle) { return mSamplerPool.Get(handle); }
		[[nodiscard]] Pipeline* AccessPipeline(THandle<Pipeline> handle) { return mPipelinePool.Get(handle); }
		[[nodiscard]] DescriptorSetLayout* AccessDescriptorSetLayout(THandle<DescriptorSetLayout> handle) { return mDescriptorSetLayoutPool.Get(handle); }
		[[nodiscard]] AccelerationStructure* AccessAccelerationStructure(THandle<AccelerationStructure> handle) { return mAccelerationStructurePool.Get(handle); }

		/** Resource creation */
		THandle<Buffer> CreateBuffer(const BufferBuilder& builder);
		THandle<Texture> CreateTexture(const TextureBuilder& builder);
		THandle<Sampler> CreateSampler(const SamplerBuilder& builder);
		THandle<Pipeline> CreatePipeline(const PipelineBuilder& builder, THandle<Pipeline> handle = {});
		THandle<DescriptorSetLayout> CreateDescriptorSetLayout(const DescriptorSetLayoutBuilder& builder);
		THandle<AccelerationStructure> CreateBLAS(const BLASBuilder& builder);
		THandle<AccelerationStructure> CreateTLAS(const TLASBuilder& builder);

		void CreateCommandBuffer(VkCommandPool mVkCommandPool, FName mName, CommandBuffer* OutCommandBuffer);

		/** Other resource related methods */
		[[nodiscard]] AccelerationStructureSizeInfo CalculateTLASSize(const TLASBuilder& builder) const;
		/** Other resource related methods end */

		/** Resource destroy */
		void DestroyBuffer(THandle<Buffer> handle);
		void DestroyTexture(THandle<Texture> handle);
		void DestroySampler(THandle<Sampler> handle);
		void DestroyPipeline(THandle<Pipeline> handle);
		void DestroyDescriptorSetLayout(THandle<DescriptorSetLayout> handle);
		void DestroyAccelerationStructure(THandle<AccelerationStructure> handle);

		void AddOnDestroyCallback(OnDestroyEvent::Delegate&& delegate);
		/** Resource destroy end */

		/** Resource helpers */
		void UploadTextureUsingStagingBuffer(THandle<Texture> handle, TArrayView<const u8> data);
		void SetResourceName(VkObjectType ObjectType, u64 Handle, const char* Name);

		/** Vulkan Getters */

		/** Initialization methods */
		void CreateSwapchain(glm::uint2 framebufferSize);
		void ResizeSwapChain(glm::uint2 newFramebufferSize);

		/** Destroy methods */
		void DestroySwapChain();
		void FlushDestroyQueue(DestroyQueue& queue);
		void FlushAllDestroyQueues();

		/** Debug */
		static VkBool32 ValidationLayerCallback(
			VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
			VkDebugUtilsMessageTypeFlagsEXT messageType,
			const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
			void* userData
		);
	};
} // Turbo
