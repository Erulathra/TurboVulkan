#pragma once

#include "CommandBuffer.h"
#include "CommonTypeDefs.h"
#include "Core/DataStructures/Handle.h"
#include "Graphics/GraphicsCore.h"
#include "Layers/Event.h"
#include "Resources.h"
#include "VkBootstrap.h"

#include "ResourceBuilders.h"
#include "Core/DataStructures/GenPool.h"
#include "Graphics/Resources.h"


DECLARE_LOG_CATEGORY(LogGPUDevice, Info, Display)

namespace Turbo
{
	class Window;
	class Engine;

	DECLARE_DELEGATE(FOnImmediateSubmit, CommandBuffer&);
	DECLARE_MULTICAST_DELEGATE(OnDestroyEvent);

	struct DestroyQueue
	{
	   TStaticStack<THandle<Buffer>, kTexturePoolSize> mBuffersToDestroy;
	   TStaticStack<THandle<Texture>, kTexturePoolSize> mTexturesToDestroy;
	   TStaticStack<THandle<Sampler>, kSamplerPoolSize> mSamplersToDestroy;
	   TStaticStack<THandle<PipelineBuilder>, kPipelinePoolSize> mPipelinesToDestroy;
	   TStaticStack<THandle<BLAS>, kBLASPoolSize> mBLASesToDestroy;
	   TStaticStack<THandle<TLAS>, kBLASPoolSize> mTLASesToDestroy;

		OnDestroyEvent delegate;
	};

	struct BufferedFrameData
	{
		VkFence mCommandBufferExecutedFence = nullptr;
		VkSemaphore mImageAcquiredSemaphore = nullptr;
		VkCommandPool mVkCommandPool;

		TUniquePtr<CommandBuffer> mMainCommandBuffer;

		DestroyQueue mDestroyQueue;
	};

	struct GPUDevice
	{
   	DELETE_COPY(GPUDevice);

      /* Resource pools */
		TGenPool<Buffer, kBufferPoolSize> mBufferPool;
		TGenPool<Texture, kTexturePoolSize> mTexturePool;
		TGenPool<Sampler, kSamplerPoolSize> mSamplerPool;
		TGenPool<Pipeline, kPipelinePoolSize> mPipelinePool;
		TGenPool<ShaderState, kSamplerPoolSize> mShaderStatePool;
		TGenPool<DescriptorSetLayout, 128> mDescriptorSetLayoutPool;
		TGenPool<BLAS, kBLASPoolSize> mBLASPool;
		TGenPool<TLAS, kTLASPoolSize> mTLASPool;

		/* Bindless resources */
		struct
		{
   		THandle<DescriptorSetLayout> mLayout;
   		VkDescriptorPool mVkPool;
   		VkDescriptorSet mVkSet;
   		TStaticStack<BindlessResourceUpdateRequest, kTexturePoolSize> mResourcesToUpdate;
		} mBindlessResources;

		/* Render graph resources */
		struct
		{
   		THandle<DescriptorSetLayout> mSetLayout = {};
         VkDescriptorPool mVkPool = {};
         VkDescriptorSet mSets[kMaxFramesInFlight] = {};
		} mRenderGraphResources;

		/* Vulkan handles */
		VkInstance mVkInstance = nullptr;
		VkPhysicalDevice mVkPhysicalDevice = nullptr;
		VkDevice mVkDevice = nullptr;
		VkQueue mVkGraphicsQueue = nullptr;
		u32 mVkGraphicsQueueFamilyIndex = std::numeric_limits<u32>::max();
		VkDescriptorPool mVkDescriptorPool = nullptr;

		VmaAllocator mVmaAllocator = nullptr;

		/** Swapchain */
		VkSwapchainKHR mVkSwapchain = nullptr;
		VkSurfaceKHR mVkWindowSurface = nullptr;
		VkSurfaceFormatKHR mVkSurfaceFormat = {};
		VkPresentModeKHR mPresentMode = {};

		THandle<Texture> mSwapChainImages[kMaxFramesInFlight];
		VkSemaphore mSubmitSemaphores[kMaxFramesInFlight];
		glm::uint2 mFramebufferSize = glm::uint2(0);
		glm::uint2 mViewportSize = glm::uint2(0);
		u32 mNumSwapChainImages = 0;

		bool mbRequestedSwapchainResize = false;

		/** Frame handing */
		BufferedFrameData mFrameData[kMaxFramesInFlight];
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
      Arena mPerFrameArena;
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

		CommandBuffer& GetMainCommandBuffer() const;
		THandle<Texture> GetPresentImage() const;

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
		[[nodiscard]] ShaderState* AccessShaderState(THandle<ShaderState> handle) { return mShaderStatePool.Get(handle); }
		[[nodiscard]] DescriptorSetLayout* AccessDescriptorSetLayout(THandle<DescriptorSetLayout> handle) { return mDescriptorSetLayoutPool.Get(handle); }
		[[nodiscard]] BLAS* AccessBLAS(THandle<BLAS> handle) { return mBLASPool.Get(handle); }
		[[nodiscard]] TLAS* AccessTLAS(THandle<TLAS> handle) { return mTLASPool.Get(handle); }

		/** Resource creation */
		THandle<Buffer> CreateBuffer(const BufferBuilder& builder);
		THandle<Texture> CreateTexture(const TextureBuilder& builder);
		THandle<Sampler> CreateSampler(const SamplerBuilder& builder);
		THandle<Pipeline> CreatePipeline(const PipelineBuilder& builder, THandle<Pipeline> handle = {});
		THandle<ShaderState> CreateShaderState(const ShaderStateBuilder& builder);
		THandle<DescriptorSetLayout> CreateDescriptorSetLayout(const DescriptorSetLayoutBuilder& builder);
		THandle<BLAS> CreateBLAS(const BLASBuilder& builder);
		THandle<TLAS> CreateTLAS(const TLASBuilder& builder);

		void CreateCommandBuffer(VkCommandPool mVkCommandPool, FName mName, CommandBuffer* OutCommandBuffer);

		/** Other resource related methods */
   	[[nodiscard]] AccelerationStructureSizeInfo CalculateTLASSize(const TLASBuilder& builder) const;
		/** Other resource related methods end */

		/** Resource destroy */
		void DestroyBuffer(THandle<Buffer> handle);
		void DestroyTexture(THandle<Texture> handle);
		void DestroySampler(THandle<Sampler> handle);
		void DestroyPipeline(THandle<Pipeline> handle);
		void DestroyShaderState(THandle<ShaderState> handle);
		void DestroyDescriptorSetLayout(THandle<DescriptorSetLayout> handle);
		void DestroyBLAS(THandle<BLAS> handle);
		void DestroyTLAS(THandle<TLAS> handle);
		void DestroyAccelerationStructure(FHandle handle);

		void AddOnDestroyCallback(OnDestroyEvent::Delegate&& delegate);
		/** Resource destroy end */

		/** Destroy immediate */
		void DestroyBufferImmediate(THandle<Buffer> handle);
		void DestroyTextureImmediate(THandle<Texture> handle);
		void DestroySamplerImmediate(THandle<Sampler> handle);
		void DestroyPipelineImmediate(THandle<Pipeline> handle);
		void DestroyShaderStateImmediate(THandle<ShaderState> handle);
		void DestroyBLASImmediate(THandle<BLAS> handle);
		void DestroyTLASImmediate(THandle<TLAS> handle);
		void DestroyAccelerationStructureImmediate(FHandle handle);

		/** Resource helpers */
		void UploadTextureUsingStagingBuffer(THandle<Texture> handle, std::span<const u8> data);
		void SetResourceName(VkObjectType ObjectType, u64 Handle, const char* Name);

		/** Vulkan Getters */

		/** Initialization methods */
		vkb::Swapchain CreateSwapchain(glm::uint2 framebufferSize);
		void CreateFrameDatas();
		void InitializeImmediateCommands();
		void InitializeBindlessResources();

		VkPresentModeKHR GetBestPresentMode();

		void ResizeSwapChain(glm::uint2 newFramebufferSize);

		/** Destroy methods */
		void DestroySwapChain();
		void DestroyFrameDatas();
		void DestroyImmediateCommands();
		void DestroyBindlessResources();
		void FlushDestroyQueues();

		/** Rendering interface */
		void UpdateBindlessResources();

		/** Debug */
		static VkBool32 ValidationLayerCallback(
			VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
			VkDebugUtilsMessageTypeFlagsEXT messageType,
			const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
			void* userData
		);
	};
} // Turbo
