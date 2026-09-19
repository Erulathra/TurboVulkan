#include "Graphics/GPUDevice.h"

#include "Assets/EngineResources.h"
#include "CommonMacros.h"
#include "Core/DataStructures/Handle.h"
#include "Core/Engine.h"
#include "Graphics/CommandBuffer.h"
#include "Graphics/GraphicsCore.h"
#include "Graphics/ResourceBuilders.h"
#include "Graphics/Resources.h"
#include "Graphics/VulkanInitializers.h"
#include "ProfilingMacros.h"
#include "ProfilingMacros.h"
#include "TurboLog.h"
#include "VkBootstrap.h"

#include "Core/Window.h"
#include "Graphics/GeometryBuffer.h"
#include "Graphics/ShaderCompiler.h"

namespace Turbo
{
   void GPUDevice::Init(Engine* engine)
	{
		TURBO_LOG(LogGPUDevice, Info, "Initializing GPU Device.");

		// TODO(SS): Replace with ZII
		new (this) GPUDevice();
		mPerFrameArena.Init(engine->mPlatformMemory->mPersistentData.Allocate(kGPUArenaSize), kGPUArenaSize);

		/* Init vk instance */
		u32 windowExtensionsCount;
		char const* const* instanceRequiredExtensions = engine->mWindow->GetVulkanRequiredExtensions(windowExtensionsCount);

		volkInitialize();

		vkb::InstanceBuilder instanceBuilder;
		instanceBuilder
			.enable_extensions(windowExtensionsCount, instanceRequiredExtensions)
#if WITH_DEBUG_RENDERING_FEATURES
			.enable_extension(VK_EXT_DEBUG_UTILS_EXTENSION_NAME)
#endif // WITH_DEBUG_RENDERING_FEATURES
#if WITH_VALIDATION_LAYERS
			.request_validation_layers(true)
			.set_debug_callback(&GPUDevice::ValidationLayerCallback)
#endif // WITH_VALIDATION_LAYERS
			.require_api_version(kVulkanVersion);

		vkb::Result<vkb::Instance> buildInstanceResult = instanceBuilder.build();
		TURBO_CHECK_MSG(buildInstanceResult, "Vulkan Instance Creation failed. Reason: {}", buildInstanceResult.error().message())

		mVkInstance = buildInstanceResult.value();
		mVkDebugUtilsMessenger = buildInstanceResult.value().debug_messenger;
		volkLoadInstanceOnly(mVkInstance);

		/* Create Vulkan surface */
		TURBO_CHECK(engine->mWindow->CreateVulkanSurface(mVkInstance, mVkWindowSurface));

		/* Select physical device */
		VkPhysicalDeviceFeatures deviceFeatures = {};
		deviceFeatures.textureCompressionBC = true;
		deviceFeatures.shaderFloat64 = true;
		deviceFeatures.shaderInt64 = true;
		deviceFeatures.multiDrawIndirect = true;

		VkPhysicalDeviceVulkan11Features device11Features = {};
		device11Features.shaderDrawParameters = true;

		VkPhysicalDeviceVulkan12Features device12Features = {};
		device12Features.bufferDeviceAddress = true;
		device12Features.descriptorIndexing = true;
		device12Features.descriptorBindingPartiallyBound = true;
		device12Features.runtimeDescriptorArray = true;
		device12Features.scalarBlockLayout = true;
		device12Features.descriptorBindingSampledImageUpdateAfterBind = true;
		device12Features.descriptorBindingStorageImageUpdateAfterBind = true;
		device12Features.descriptorBindingUniformBufferUpdateAfterBind = true;
		device12Features.descriptorBindingStorageBufferUpdateAfterBind = true;
		device12Features.storagePushConstant8 = true;
		device12Features.shaderInt8 = true;
		device12Features.drawIndirectCount = true;

		VkPhysicalDeviceVulkan13Features device13Features = {};
		device13Features.dynamicRendering = true;
		device13Features.synchronization2 = true;

		VkPhysicalDeviceAccelerationStructureFeaturesKHR accelerationStructureFeatures = {};
		accelerationStructureFeatures.accelerationStructure = true;
		accelerationStructureFeatures.descriptorBindingAccelerationStructureUpdateAfterBind = true;

		VkPhysicalDeviceRayTracingPipelineFeaturesKHR rayTracingPipelineFeatures = {};
		rayTracingPipelineFeatures.rayTracingPipeline = true;

		VkPhysicalDeviceRayQueryFeaturesKHR rayQueryFeatures = {};
		rayQueryFeatures.rayQuery = true;

		vkb::PhysicalDeviceSelector physicalDeviceSelector(buildInstanceResult.value());
		physicalDeviceSelector
			.set_surface(mVkWindowSurface)
			.require_present(true)
			.set_required_features(deviceFeatures)
			.set_required_features_11(device11Features)
			.set_required_features_12(device12Features)
			.set_required_features_13(device13Features)
			.set_minimum_version(1, 3)
			.prefer_gpu_device_type(vkb::PreferredDeviceType::discrete)
   		// Required to present image
			.add_required_extension(VK_KHR_SWAPCHAIN_EXTENSION_NAME)
   		// Ray tracing required extensions
			.add_required_extension(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME)
			.add_required_extension(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME)
			.add_required_extension_features(accelerationStructureFeatures)
			.add_required_extension(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME)
			.add_required_extension(VK_KHR_RAY_QUERY_EXTENSION_NAME)
			.add_required_extension_features(rayTracingPipelineFeatures)
			.add_required_extension_features(rayQueryFeatures);

		vkb::Result<vkb::PhysicalDevice> selectPhysicalDeviceResult = physicalDeviceSelector.select();
		TURBO_CHECK_MSG(selectPhysicalDeviceResult, "Physical device selection failed. Reason: {}", selectPhysicalDeviceResult.error().message())

		vkb::PhysicalDevice physicalDevice = selectPhysicalDeviceResult.value();
		mVkPhysicalDevice = selectPhysicalDeviceResult.value();
		TURBO_LOG(LogGPUDevice, Info, "Selected {} as primary physical device.", physicalDevice.name);

		/* Fetch selected physical device properties */
		mVkAccelerationStructureProperties = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR,
			.pNext = nullptr,
		};
		mVkRayTracingProperties = {
		   .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR,
			.pNext = &mVkAccelerationStructureProperties,
		};
		mVkPhysicalDeviceProperties = {
			.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
			.pNext = &mVkRayTracingProperties,
		};
		vkGetPhysicalDeviceProperties2(mVkPhysicalDevice, &mVkPhysicalDeviceProperties);

		/* Create device */
		vkb::DeviceBuilder deviceBuilder(physicalDevice);
		vkb::Result<vkb::Device> buildDeviceResult = deviceBuilder.build();
		TURBO_CHECK_MSG(buildDeviceResult, "Device creation failed. Reason: {}", buildDeviceResult.error().message())

		mVkDevice = buildDeviceResult.value();
		volkLoadDevice(mVkDevice);

		vkb::Result<VkQueue> getQueueResult = buildDeviceResult->get_queue(vkb::QueueType::graphics);
		TURBO_CHECK_MSG(getQueueResult, "Queue query failed. Reason: {}", getQueueResult.error().message())
		mVkGraphicsQueue = getQueueResult.value();

		vkb::Result<u32> getQueueIndexResult = buildDeviceResult->get_queue_index(vkb::QueueType::graphics);
		TURBO_CHECK_MSG(getQueueIndexResult, "Queue family query failed. Reason: {}", getQueueIndexResult.error().message())
		mVkGraphicsQueueFamilyIndex = getQueueIndexResult.value();

		const u32 presentQueueFamily = buildDeviceResult->get_queue_index(vkb::QueueType::present).value();

		TURBO_CHECK_MSG(
			mVkGraphicsQueueFamilyIndex == presentQueueFamily,
			"Graphics queue family ({}) is different than present queue family ({}).",
			mVkGraphicsQueueFamilyIndex,
			presentQueueFamily
		)

		/* Init VMA */
		VmaAllocatorCreateInfo createInfo = {};
		createInfo.vulkanApiVersion = VK_API_VERSION_1_3;
		createInfo.physicalDevice = mVkPhysicalDevice;
		createInfo.device = mVkDevice;
		createInfo.instance = mVkInstance;
		createInfo.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;

		VmaVulkanFunctions vmaVulkanFunctions = {};
		vmaImportVulkanFunctionsFromVolk(&createInfo, &vmaVulkanFunctions);
		createInfo.pVulkanFunctions = &vmaVulkanFunctions;

		CHECK_VULKAN(vmaCreateAllocator(&createInfo, &mVmaAllocator));

		/* Initialize immediate commands */
		const VkFenceCreateInfo fenceCreateInfo = VkInit::FenceCreateInfo(VK_FENCE_CREATE_SIGNALED_BIT);
		CHECK_VULKAN(vkCreateFence(mVkDevice, &fenceCreateInfo, nullptr, &mImmediateCommandsFence))

		VkCommandPoolCreateInfo commandPoolCreateInfo = VkInit::CommandPoolCreateInfo(
			mVkGraphicsQueueFamilyIndex,
			VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT
		);
		TURBO_CHECK(vkCreateCommandPool(mVkDevice, &commandPoolCreateInfo, nullptr, &mImmediateCommandsPool))

		CreateCommandBuffer(mImmediateCommandsPool, FName("ImmediateGPUCommands"), &mImmediateCommandsBuffer);

		EngineResources::InitEngineSamplers(this);
		EngineResources::InitEngineTextures(this);

		InitializeBindlessResources();

#if WITH_PROFILER
      CHECK_VULKAN(vkResetCommandPool(mVkDevice, mImmediateCommandsPool, 0));
		mTraceGpuCtx = TRACE_CREATE_GPU_CTX(
			mVkInstance,
			mVkPhysicalDevice,
			mVkDevice,
			mVkGraphicsQueue,
			mImmediateCommandsBuffer.mVkCommandBuffer,
			vkGetInstanceProcAddr,
			vkGetDeviceProcAddr
		);
#endif // WITH_PROFILER

		CreateSwapchain(engine->mWindow->GetFrameBufferSize());
		CreateFrameDatas();

		mPerFrameArena.Clear();
	}

	void GPUDevice::RecreatePipelines()
	{
	   WaitIdle();

		TURBO_LOG(LogGPUDevice, Info, "Recompiling pipelines")

		mPipelinePool.ForEachEntry(
			[&](THandle<Pipeline> pipelineHandle)
			{
				Pipeline* pipeline = mPipelinePool.Get(pipelineHandle);

				DestroyShaderState(pipeline->mShaderState);

				vkDestroyPipelineLayout(mVkDevice, pipeline->mVkLayout, nullptr);
				vkDestroyPipeline(mVkDevice, pipeline->mVkPipeline, nullptr);

				CreatePipeline(*pipeline->mPipelineBuilder, pipelineHandle);
			});
	}

	void GPUDevice::HandleEvent(FEventBase& event)
	{
	   // TODO(SS): Handle window resize event
	}

	void GPUDevice::InitializeImmediateCommands()
	{
	}

	void GPUDevice::InitializeBindlessResources()
	{
		TURBO_LOG(LogGPUDevice, Info, "Initializing bindless resources")

		const VkDescriptorPoolSize poolSizes[] = {
		   {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,              kTexturePoolSize},
		   {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,              kTexturePoolSize},
		   {VK_DESCRIPTOR_TYPE_SAMPLER,                    kSamplerPoolSize},
		   {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, kTLASPoolSize},
		};
		const VkDescriptorPoolCreateInfo poolCreateInfo = {
		   .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
			.pNext = nullptr,
			.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,
			.maxSets = 1,
			.poolSizeCount = ArrayLen(poolSizes),
			.pPoolSizes = poolSizes,
		};
		CHECK_VULKAN(vkCreateDescriptorPool(mVkDevice, &poolCreateInfo, nullptr, &mBindlessResources.mVkPool))
		SetResourceName(VK_OBJECT_TYPE_DESCRIPTOR_POOL, (u64)mBindlessResources.mVkPool, "BindlessResourcesPool");

		const VkDescriptorBindingFlags bindingFlags = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
		mBindlessResources.mLayout = CreateDescriptorSetLayout({
		   .mBindings = {
				{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,              BindlessResourcesBindings::kSampledImage, kTexturePoolSize, bindingFlags, FName("texturePool")},
				{VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,              BindlessResourcesBindings::kStorageImage, kTexturePoolSize, bindingFlags, FName("rwTexturePool")},
				{VK_DESCRIPTOR_TYPE_SAMPLER,                    BindlessResourcesBindings::kSampledImage, kSamplerPoolSize, bindingFlags, FName("samplerPool")},
				{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, BindlessResourcesBindings::kTLAS,         kTLASPoolSize,    bindingFlags, FName("tlasPool")},
			},
			.mFlags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,
			.mName = FName("BindlessResources")
		});
		TURBO_CHECK(mBindlessResources.mLayout)

		const DescriptorSetLayout* descriptorSetLayout = AccessDescriptorSetLayout(mBindlessResources.mLayout);
		const VkDescriptorSetAllocateInfo allocateInfo = {
   		   .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
   		   .pNext = nullptr,
   			.descriptorPool = mVkDescriptorPool,
   			.descriptorSetCount = 1,
            .pSetLayouts = &descriptorSetLayout->mVkLayout,
   		};
      TURBO_CHECK(vkAllocateDescriptorSets(mVkDevice, &allocateInfo, &mBindlessResources.mVkSet))
      SetResourceName(VK_OBJECT_TYPE_DESCRIPTOR_SET, (u64)mBindlessResources.mVkSet, "BindlessResourcesSet");
	}

	THandle<Buffer> GPUDevice::CreateBuffer(const BufferBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		const THandle<Buffer> handle = mBufferPool.Acquire();
		TURBO_CHECK(handle)

		#if WITH_ASSERTIONS
		if ((builder.mBufferFlags & EBufferFlags::UniformBuffer) == EBufferFlags::UniformBuffer)
		{
   		TURBO_CHECK(builder.mSize < kMaxUniformBufferSize);
		}
		#endif // WITH_ASSERTIONS

		Buffer* buffer = AccessBuffer(handle);
		buffer->mDeviceSize = builder.mSize;

		buffer->mName = builder.mName;
		buffer->mBufferFlags = builder.mBufferFlags;

		VkBufferCreateInfo createInfo = {
		   .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.pNext = nullptr,
		};

		createInfo.size = buffer->mDeviceSize;
		createInfo.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::UniformBuffer) != 0 ? VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::StorageBuffer) != 0 ? VK_BUFFER_USAGE_STORAGE_BUFFER_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::IndexBuffer) != 0 ? VK_BUFFER_USAGE_INDEX_BUFFER_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::TransferSrc) != 0 ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::IndirectBuffer) != 0 ? VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::AccelerationStructureStorage) != 0 ? VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR : 0;
		createInfo.usage |= (builder.mBufferFlags & EBufferFlags::AccelerationStructureInput) != 0 ? VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR : 0;

		VmaAllocationCreateInfo allocationCreateInfo = {
		   .usage = VMA_MEMORY_USAGE_AUTO
		};

		allocationCreateInfo.flags |= (builder.mBufferFlags & EBufferFlags::CreateMapped) != 0
        	? (VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT) : 0;

		// Align AS buffer to required alignment
		DeviceSize minAlignment = 0;
		if ((builder.mBufferFlags & EBufferFlags::AccelerationStructureStorage) != 0)
		{
			minAlignment = mVkAccelerationStructureProperties.minAccelerationStructureScratchOffsetAlignment;
		}

		VmaAllocationInfo allocationInfo = {};
		CHECK_VULKAN(vmaCreateBufferWithAlignment(
			mVmaAllocator,
			&createInfo,
			&allocationCreateInfo,
			minAlignment,
			&buffer->mVkBuffer,
			&buffer->mAllocation,
			&allocationInfo
		))
		SetResourceName(VK_OBJECT_TYPE_BUFFER, (u64)buffer->mVkBuffer, builder.mName.ToCString());

		buffer->mMappedAddress = static_cast<ByteType*>(allocationInfo.pMappedData);

		const VkBufferDeviceAddressInfo deviceAddressInfo = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO,
			.pNext = nullptr,
			.buffer = buffer->mVkBuffer,
		};
		buffer->mDeviceAddress = vkGetBufferDeviceAddress(mVkDevice, &deviceAddressInfo);
		TURBO_CHECK(buffer->mDeviceAddress != 0)

		if (builder.mInitialData)
		{
   		VkMemoryPropertyFlags memoryProperties;
         vmaGetAllocationMemoryProperties(mVmaAllocator, buffer->mAllocation, &memoryProperties);

			if (memoryProperties & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
			{
				TRACE_ZONE_SCOPED_N("Copy mapped")
				CHECK_VULKAN(vmaCopyMemoryToAllocation(mVmaAllocator, builder.mInitialData, buffer->mAllocation, 0, builder.mSize));
			}
			else // Use staging buffer
			{
				TRACE_ZONE_SCOPED_N("Copy staging buffer")

				ImmediateSubmit([&](CommandBuffer* cmd)
				{
					const BufferBuilder stagingBufferBuilder = BufferBuilder::CreateStagingBuffer(builder.mInitialData, builder.mSize);
					const THandle<Buffer> stagingBuffer = CreateBuffer(stagingBufferBuilder);

					cmd->CopyBuffer(stagingBuffer, handle, builder.mSize);
					DestroyBuffer(stagingBuffer);
				});
			}
		}

		return handle;
	}

	THandle<Texture> GPUDevice::CreateTexture(const TextureBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		using namespace TextureFormat;

		const THandle<Texture> handle = mTexturePool.Acquire();
		TURBO_CHECK(handle)

		Texture* texture = AccessTexture(handle);
		*texture = {
			.mFlags = builder.mFlags,
			.mFormat = builder.mFormat,
			.mDepth = builder.mDepth,
			.mNumMips = builder.mNumMips,

			.mHandle = handle,
			.mName = builder.mName
		};

		/* Create Image */
		VkImageCreateInfo imageCreateInfo = {
		   .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
			.pNext = nullptr,

			.imageType = ToVkImageType(builder.mType),
			.format = builder.mFormat,
			.extent = {
			   .width  = builder.mWidth,
				.height = builder.mHeight,
			   .depth  = builder.mDepth
			},
			.mipLevels = builder.mNumMips,

			// Hardcoded
			.arrayLayers = 1,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.tiling = VK_IMAGE_TILING_OPTIMAL,
		};

		const bool bStorageImage = (builder.mFlags & ETextureFlags::StorageImage) != 0;

		imageCreateInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		imageCreateInfo.usage |= (builder.mFlags & ETextureFlags::SampledImage) != 0 ? VK_IMAGE_USAGE_SAMPLED_BIT : 0;
		imageCreateInfo.usage |= (builder.mFlags & ETextureFlags::StorageImage) != 0 ? VK_IMAGE_USAGE_STORAGE_BIT: 0;

		if ((builder.mFlags & ETextureFlags::RenderTarget) != 0)
		{
		   imageCreateInfo.usage |= HasDepthOrStencil(builder.mFormat)
					? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT
					: VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		}

		imageCreateInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		imageCreateInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		VmaAllocationCreateInfo allocationCreateInfo = {
		   .usage = VMA_MEMORY_USAGE_AUTO,
		};

		VmaAllocationInfo allocationInfo = {};
		CHECK_VULKAN(vmaCreateImage(
			mVmaAllocator,
			&imageCreateInfo,
			&allocationCreateInfo,
			&texture->mVkImage,
			&texture->mAllocation,
			&allocationInfo
		));

		/* Create Image View */
		VkImageViewCreateInfo viewCreateInfo = {
		   .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
			.pNext = nullptr,
			.image = texture->mVkImage,
			.viewType = ToVkImageViewType(builder.mType),
			.format = builder.mFormat,
			.subresourceRange = {
			   .aspectMask = HasDepthOrStencil(builder.mFormat) ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT,
				.levelCount = builder.mNumMips,
				.layerCount = 1
			}
		};

		CHECK_VULKAN(vkCreateImageView(mVkDevice, &viewCreateInfo, nullptr, &texture->mVkImageView));

		SetResourceName(VK_OBJECT_TYPE_IMAGE, (u64)texture->mVkImage, texture->mName.ToCString());
		SetResourceName(VK_OBJECT_TYPE_IMAGE_VIEW, (u64)texture->mVkImageView, texture->mName.ToCString());

		/* Schedule binding */
		mBindlessResources.mResourcesToUpdate.Emplace(EResourceType::Texture, handle.GetIndex(), handle);
		if ((builder.mFlags & ETextureFlags::StorageImage) != 0)
		{
   		mBindlessResources.mResourcesToUpdate.Emplace(EResourceType::RWTexture, handle.GetIndex(), handle);
		}

		return handle;
	}

	THandle<Sampler> GPUDevice::CreateSampler(const SamplerBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		const THandle<Sampler> handle = mSamplerPool.Acquire();
		Sampler* sampler = AccessSampler(handle);
		TURBO_CHECK(sampler);

		*sampler = {
   		.mMinFilter = builder.mMinFilter,
   		.mMagFilter = builder.mMagFilter,
   		.mMipFilter = builder.mMipFilter,
		   .mAddressMode = builder.mAddressMode,

			.mHandle = handle,
			.mName = builder.mName
		};

		const VkSamplerCreateInfo createInfo = {
		   .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
			.pNext = nullptr,

			.magFilter = ToVkFilter(builder.mMagFilter),
			.minFilter = ToVkFilter(builder.mMinFilter),
			.mipmapMode = ToVkSamplerMipmapMode(builder.mMipFilter),

			.addressModeU = ToVkSamplerAddressMode(builder.mAddressMode),
			.addressModeV = ToVkSamplerAddressMode(builder.mAddressMode),
			.addressModeW = ToVkSamplerAddressMode(builder.mAddressMode),

			.anisotropyEnable = VK_FALSE,
			.compareEnable = VK_FALSE,

			.minLod = 0,
			.maxLod = VK_LOD_CLAMP_NONE,

			.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK,
			.unnormalizedCoordinates = VK_FALSE,
		};

		CHECK_VULKAN(vkCreateSampler(mVkDevice, &createInfo, nullptr, &sampler->mVkSampler));
		SetResourceName(VK_OBJECT_TYPE_SAMPLER, (u64)sampler->mVkSampler, builder.mName.ToCString());

		mBindlessResources.mResourcesToUpdate.Emplace(EResourceType::Sampler, handle.GetIndex(), handle);

		return handle;
	}

	THandle<Pipeline> GPUDevice::CreatePipeline(const PipelineBuilder& builder, THandle<Pipeline> handle)
	{
		TRACE_ZONE_SCOPED()

		// NOTE(SS): This allows us to recreate pipepline without handle invalidation
		if (handle.IsValid() == false)
		{
   		THandle<Pipeline> handle = mPipelinePool.Acquire();
		}
		TURBO_CHECK(handle)

		Pipeline* pipeline = mPipelinePool.Get(handle);
		TURBO_CHECK(pipeline)

		THandle<ShaderState> shaderStateHandle = CreateShaderState(builder.mShaderStateBuilder);
		ShaderState* shaderState = AccessShaderState(shaderStateHandle);
		TURBO_CHECK(shaderState)

		*pipeline = {
   		.mShaderState = shaderStateHandle,
		   .mPipelineBuilder = new PipelineBuilder(builder), // TODO(SS): Replace with handle/index.
			.mHandle = handle,
			.mName = builder.mName
		};

		VkDescriptorSetLayout vkLayouts[kNumDescriptorSets];

		// Bind bindless descriptor set layout
		const DescriptorSetLayout* bindlessSetLayout = mDescriptorSetLayoutPool.Get(mBindlessResources.mLayout);
		TURBO_CHECK(bindlessSetLayout);
		vkLayouts[0] = bindlessSetLayout->mVkLayout;

		// Bind render graph descriptor set
		const DescriptorSetLayout* renderGraphSetLayout = mDescriptorSetLayoutPool.Get(mRenderGraphResources.mSetLayout);
		TURBO_CHECK(renderGraphSetLayout);
		vkLayouts[1] = renderGraphSetLayout->mVkLayout;

		VkPushConstantRange pushConstantRange = {
   		.stageFlags = VK_SHADER_STAGE_ALL,
		   .offset = 0,
			.size = builder.mPushConstantSize,
		};

		VkPipelineLayoutCreateInfo pipelineLayoutCreateInfo = {
		   .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
			.pNext = nullptr,
			.setLayoutCount = kNumDescriptorSets,
			.pSetLayouts = vkLayouts,
			.pushConstantRangeCount = 1,
			.pPushConstantRanges = &pushConstantRange,
		};
		CHECK_VULKAN(vkCreatePipelineLayout(mVkDevice, &pipelineLayoutCreateInfo, nullptr, &pipeline->mVkLayout));

		if (shaderState->mbGraphicsPipeline)
		{
		   VkPipelineRenderingCreateInfo pipelineRenderingCreateInfo = {
				.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
				.pNext = nullptr,
			};

		   VkGraphicsPipelineCreateInfo pipelineCreateInfo = {
				.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
				.pNext = &pipelineRenderingCreateInfo,
				.stageCount = shaderState->mNumActiveShaders,
				.pStages = shaderState->mShaderStageCrateInfo,
				.layout = pipeline->mVkLayout,
			};

			/* Vertex input */
			const VkPipelineVertexInputStateCreateInfo vertexInputState = {
			   .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
				.pNext = nullptr
			};
			pipelineCreateInfo.pVertexInputState = &vertexInputState;

			/* Input Assembly */
			const VkPipelineInputAssemblyStateCreateInfo inputAssemblyState = {
			   .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
				.pNext = nullptr,

				.topology = builder.mTopology,
				.primitiveRestartEnable = VK_FALSE,
			};
			pipelineCreateInfo.pInputAssemblyState = &inputAssemblyState;

			/* Color blending */
			const u32 numColorAttachments = builder.mPipelineRenderingBuilder.mColorAttachmentFormats.mSize;

			VkPipelineColorBlendAttachmentState colorBlendAttachments[kMaxColorAttachments];
			for (u32 stateId = 0; stateId < numColorAttachments; ++stateId)
			{
				const BlendState& blendState =
      			stateId < builder.mBlendStateBuilder.mSize
					? builder.mBlendStateBuilder[stateId]
					: BlendState::CreateNoBlending();

				colorBlendAttachments[stateId] = {
					.blendEnable = ToVkBool(blendState.mbBlendEnabled),

					.srcColorBlendFactor = blendState.mSrcColorFactor,
					.dstColorBlendFactor = blendState.mDstColorFactor,
					.colorBlendOp = blendState.mColorOperator,

					.srcAlphaBlendFactor = blendState.mSrcAlphaFactor,
					.dstAlphaBlendFactor = blendState.mDstAlphaFactor,
					.alphaBlendOp = blendState.mAlphaOperator,

					.colorWriteMask = kRGBABits,
				};
			}

			const VkPipelineColorBlendStateCreateInfo colorBlending = {
			   .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
				.pNext = nullptr,
				.logicOpEnable = VK_FALSE,
				.attachmentCount = builder.mBlendStateBuilder.mSize,
				.pAttachments = colorBlendAttachments,
			};
			pipelineCreateInfo.pColorBlendState = &colorBlending;

			/* Depth Stencil */
			const VkPipelineDepthStencilStateCreateInfo depthStencil = {
			   .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
				.pNext = nullptr,
				.depthTestEnable = ToVkBool(builder.mDepthStencilBuilder.mbEnableDepthTest),
				.depthWriteEnable = ToVkBool(builder.mDepthStencilBuilder.mbEnableWriteDepth),
				.depthCompareOp = builder.mDepthStencilBuilder.mDepthCompareOperator,
				.stencilTestEnable = ToVkBool(builder.mDepthStencilBuilder.mbEnableStencil),
				.minDepthBounds = 0.f,
				.maxDepthBounds = 1.f,
			};
			pipelineCreateInfo.pDepthStencilState = &depthStencil;

			if (builder.mDepthStencilBuilder.mbEnableStencil)
			{
				TURBO_UNINPLEMENTED()
			}

			/* MSAA */
			const VkPipelineMultisampleStateCreateInfo multisampleState = {
			   .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
				.pNext = nullptr,
				.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
				.sampleShadingEnable = VK_FALSE,
			};
			pipelineCreateInfo.pMultisampleState = &multisampleState;

			/* Rasterizer state */
			const VkPipelineRasterizationStateCreateInfo rasterizationState = {
			   .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
				.pNext = nullptr,
				.depthClampEnable = VK_FALSE,
				.rasterizerDiscardEnable = VK_FALSE,
				.polygonMode = VK_POLYGON_MODE_FILL,
				.cullMode = builder.mRasterizationBuilder.mCullMode,
				.frontFace = builder.mRasterizationBuilder.mFrontFace,
				.depthBiasEnable = VK_FALSE,
				.lineWidth = 1.f,
			};
			pipelineCreateInfo.pRasterizationState = &rasterizationState;

			/* Tesselation (unimplemented) */
			pipelineCreateInfo.pTessellationState = nullptr;

			/* Viewport state (default, overridden by dynamic state) */
			const VkPipelineViewportStateCreateInfo viewportState = {
			   .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
				.pNext = nullptr,
				.viewportCount = 1,
				.scissorCount = 1,
			};
			pipelineCreateInfo.pViewportState = &viewportState;

			/* Dynamic states */
			const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
			const VkPipelineDynamicStateCreateInfo dynamicStateCreateInfo = {
			   .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
				.pNext = nullptr,
				.pDynamicStates = dynamicStates,
				.dynamicStateCount = ArrayLen(dynamicStates)
			};
			pipelineCreateInfo.pDynamicState = &dynamicStateCreateInfo;

			pipelineRenderingCreateInfo = {
			   .colorAttachmentCount = numColorAttachments,
				.pColorAttachmentFormats = builder.mPipelineRenderingBuilder.mColorAttachmentFormats.mData,
				.depthAttachmentFormat = builder.mPipelineRenderingBuilder.mDepthAttachmentFormat,
			};

			TURBO_CHECK_MSG(
				(numColorAttachments > 0 || builder.mPipelineRenderingBuilder.mDepthAttachmentFormat != VK_FORMAT_UNDEFINED),
				"Pipeline needs to have at least 1 attachment."
			)

			TRACE_ZONE(DriverCreatePipeline, "Driver: Create Pipeline")
			CHECK_VULKAN(vkCreateGraphicsPipelines(mVkDevice, nullptr, 1, &pipelineCreateInfo, nullptr, &pipeline->mVkPipeline));
			TRACE_ZONE_END(DriverCreatePipeline)

			pipeline->mVkBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
		}
		else
		{
   		TURBO_CHECK(shaderState->mNumActiveShaders == 1)
			VkComputePipelineCreateInfo pipelineCreateInfo = {
			   .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
				.pNext = nullptr,
				.stage = shaderState->mShaderStageCrateInfo[0],
				.layout = pipeline->mVkLayout,
			};

			TRACE_ZONE(DriverCreatePipeline, "Driver: Create Pipeline")
			CHECK_VULKAN(vkCreateComputePipelines(mVkDevice, nullptr, 1, &pipelineCreateInfo, nullptr, &pipeline->mVkPipeline));
			TRACE_ZONE_END(DriverCreatePipeline)

			pipeline->mVkBindPoint = VK_PIPELINE_BIND_POINT_COMPUTE;
		}

		SetResourceName(VK_OBJECT_TYPE_PIPELINE, (u64)pipeline->mVkPipeline, builder.mName.ToCString());

		return handle;
	}

	THandle<DescriptorSetLayout> GPUDevice::CreateDescriptorSetLayout(const DescriptorSetLayoutBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		THandle<DescriptorSetLayout> handle = mDescriptorSetLayoutPool.Acquire();
		TURBO_CHECK(handle)

		DescriptorSetLayout* layout = mDescriptorSetLayoutPool.Get(handle);
		TURBO_CHECK(layout)
		layout->mHandle = handle;

		const u32 numBindings = builder.mBindings.mSize;
      VkDescriptorBindingFlags bindingFlags[kMaxDescriptorsPerSet];
      VkDescriptorSetLayoutBinding vkBindings[kMaxDescriptorsPerSet];

		for (u32 bindingId = 0; bindingId < numBindings; ++bindingId)
		{
			const Binding& builderBinding = builder.mBindings[bindingId];
			bindingFlags[bindingId] = builderBinding.mFlags;

			vkBindings[bindingId] = {
				.binding = builderBinding.mIndex,
				.descriptorType = builderBinding.mType,
				.descriptorCount = builderBinding.mCount,
				.stageFlags = VK_SHADER_STAGE_ALL,
			};
		}

		const VkDescriptorSetLayoutBindingFlagsCreateInfo bindingFlagsCreateInfo = {
		   .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,
			.pNext = nullptr,
			.bindingCount = numBindings,
			.pBindingFlags = bindingFlags,
		};

		const VkDescriptorSetLayoutCreateInfo layoutCreateInfo = {
		   .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
			.pNext = &bindingFlagsCreateInfo,
			.flags = builder.mFlags,
			.bindingCount = numBindings,
			.pBindings = vkBindings,
		};

		CHECK_VULKAN(vkCreateDescriptorSetLayout(mVkDevice, &layoutCreateInfo, nullptr, &layout->mVkLayout));

		return handle;
	}

	THandle<ShaderState> GPUDevice::CreateShaderState(const ShaderStateBuilder& builder)
	{
		TRACE_ZONE_SCOPED()

		THandle<ShaderState> handle = {};

		if (builder.mSize == 0)
		{
			TURBO_LOG(LogGPUDevice, Warn, "Empty shader stage.");
			return handle;
		}

		handle = mShaderStatePool.Acquire();
		TURBO_CHECK(handle)

		ShaderState* shaderState = mShaderStatePool.Get(handle);
		TURBO_CHECK(shaderState)

		*shaderState = {
		   .mShaderStageCrateInfo = {},
			.
		};

		shaderState->mShaderStageCrateInfo = {};
		shaderState->mbGraphicsPipeline = true;
		shaderState->mNumActiveShaders = 0;
		shaderState->mHandle = handle;
		shaderState->mName = builder.mName;

		if (builder.mStages[0].mStage == vk::ShaderStageFlagBits::eCompute)
		{
			TURBO_CHECK_MSG(builder.mStagesCount == 1, "ComputePipeline supports only 1 compute shader.")
			shaderState->mbGraphicsPipeline = false;
		}

		std::unordered_set<vk::ShaderStageFlagBits> processedStages;

		for (u32 shaderStageId = 0; shaderStageId < builder.mStagesCount; ++shaderStageId)
		{
			const ShaderStage& shaderStage = builder.mStages[shaderStageId];

			auto insertionResult = processedStages.insert(shaderStage.mStage);
			TURBO_CHECK_MSG(insertionResult.second, "Only one shader per stage is supported.")

			const vk::ShaderModule shaderModule = shaderCompiler.CompileShader(mVkDevice, shaderStage);
			TURBO_CHECK(shaderModule);

			SetResourceName(shaderModule, shaderStage.mShaderName);

			vk::PipelineShaderStageCreateInfo& stageCreateInfo = shaderState->mShaderStageCrateInfo[shaderStageId];
			*stageCreateInfo = vk::PipelineShaderStageCreateInfo();
			stageCreateInfo.pName = "main";
			stageCreateInfo.setStage(shaderStage.mStage);
			stageCreateInfo.module = shaderModule;
		}

		shaderState->mNumActiveShaders = builder.mStagesCount;
		shaderState->mName = builder.mName;

		return handle;
	}

	THandle<BLAS> GPUDevice::CreateBLAS(const BLASBuilder& builder)
	{
		THandle<BLAS> handle = mBLASPool.Acquire();
		BLAS* blas = mBLASPool.Get(handle);
		blas->mName = builder.mName;
		blas->mType = EAccelerationStructureType::BLAS;

		const Buffer* vertexBuffer = AccessBuffer(builder.mVertexBuffer);
		const Buffer* indexBuffer = AccessBuffer(builder.mIndexBuffer);
		TURBO_CHECK(vertexBuffer && indexBuffer)

		vk::AccelerationStructureGeometryKHR geometry = {};
		geometry.geometryType = vk::GeometryTypeKHR::eTriangles;
		geometry.flags = builder.mGeometryFlags;

		vk::AccelerationStructureGeometryTrianglesDataKHR& triangleData = geometry.geometry.triangles;
		triangleData.vertexFormat = builder.mVertexFormat;
		triangleData.vertexData = vertexBuffer->mDeviceAddress;
		triangleData.vertexStride = sizeof(glm::float3);
		triangleData.maxVertex = builder.mNumVertices - 1;
		triangleData.indexType = builder.mIndexType;
		triangleData.indexData = indexBuffer->mDeviceAddress;
		triangleData.transformData = {};

		vk::AccelerationStructureBuildGeometryInfoKHR buildGeometryInfo = {};
		buildGeometryInfo.type = vk::AccelerationStructureTypeKHR::eBottomLevel;
		buildGeometryInfo.flags = vk::BuildAccelerationStructureFlagBitsKHR::ePreferFastTrace;
		buildGeometryInfo.mode = vk::BuildAccelerationStructureModeKHR::eBuild;
		buildGeometryInfo.geometryCount = 1;
		buildGeometryInfo.pGeometries = &geometry;

		// Compute requested size
		const vk::AccelerationStructureBuildSizesInfoKHR sizeInfo = mVkDevice.getAccelerationStructureBuildSizesKHR(
			vk::AccelerationStructureBuildTypeKHR::eDevice,
			buildGeometryInfo,
			{builder.mNumVertices / 3}
		);

		// Create storage buffer
		const std::string storageBufferName = fmt::format("{}_Storage", builder.mName);
		BufferBuilder bufferBuilder = {
			.mBufferFlags = EBufferFlags::AccelerationStructureStorage,
			.mSize = sizeInfo.accelerationStructureSize,
			.mName = builder.mName
		};
		blas->mBuffer = CreateBuffer(bufferBuilder);
		const Buffer* storageBuffer = AccessBuffer(blas->mBuffer);
		vk::AccelerationStructureCreateInfoKHR createInfo = {};
		createInfo.buffer = storageBuffer->mVkBuffer;
		createInfo.size = sizeInfo.accelerationStructureSize;
		createInfo.type = vk::AccelerationStructureTypeKHR::eBottomLevel;

		// Create blas
		CHECK_VULKAN_RESULT(blas->mVkAccelerationStructure, mVkDevice.createAccelerationStructureKHR(createInfo));
		SetResourceName(blas->mVkAccelerationStructure, blas->mName);
		buildGeometryInfo.dstAccelerationStructure = blas->mVkAccelerationStructure;

		blas->mDeviceAddress = mVkDevice.getAccelerationStructureAddressKHR(blas->mVkAccelerationStructure);
		TURBO_CHECK(blas->mDeviceAddress != 0)

		// Create temp scratch data buffer
		const BufferBuilder scratchBufferBuilder = BufferBuilder::CreateScratchBuffer(sizeInfo.buildScratchSize);
		const THandle<Buffer> scratchBufferHandle = CreateBuffer(scratchBufferBuilder);
		const Buffer* scratchBuffer = AccessBuffer(scratchBufferHandle);
		buildGeometryInfo.scratchData = scratchBuffer->mDeviceAddress;

		// Fill build range info
		vk::AccelerationStructureBuildRangeInfoKHR buildRangeInfo = {};
		buildRangeInfo.primitiveCount = builder.mNumVertices / 3;
		buildRangeInfo.primitiveOffset = 0;
		buildRangeInfo.firstVertex = 0;
		buildRangeInfo.transformOffset = 0;

		ImmediateSubmit([&](CommandBuffer* cmd)
		{
			const vk::AccelerationStructureBuildRangeInfoKHR* buildRangeInfoPtr = &buildRangeInfo;
			cmd->mVkCommandBuffer.buildAccelerationStructuresKHR(1, &buildGeometryInfo, &buildRangeInfoPtr);
		});

		DestroyBuffer(scratchBufferHandle);
		return handle;
	}

	THandle<TLAS> GPUDevice::CreateTLAS(const TLASBuilder& builder)
	{
		THandle<TLAS> handle = mTLASPool.Acquire();
		TLAS* tlas = mTLASPool.Get(handle);
		tlas->mName = builder.mName;
		tlas->mType = EAccelerationStructureType::TLAS;

		vk::AccelerationStructureGeometryInstancesDataKHR instancesData;
		instancesData.arrayOfPointers = false;
		instancesData.data = nullptr;

		vk::AccelerationStructureGeometryKHR geometry = {};
		geometry.geometryType = vk::GeometryTypeKHR::eInstances;
		geometry.geometry.instances = instancesData;

		vk::AccelerationStructureBuildGeometryInfoKHR buildGeometryInfo = {};
		buildGeometryInfo.type = vk::AccelerationStructureTypeKHR::eTopLevel;
		buildGeometryInfo.geometryCount = 1;
		buildGeometryInfo.pGeometries = &geometry;

		const vk::AccelerationStructureBuildSizesInfoKHR sizeInfo = mVkDevice.getAccelerationStructureBuildSizesKHR(
			vk::AccelerationStructureBuildTypeKHR::eDevice,
			buildGeometryInfo,
			builder.mNumInstances
		);

		// Create storage buffer
		const std::string storageBufferName = fmt::format("{}_Storage", builder.mName);
		BufferBuilder bufferBuilder = {
			.mBufferFlags = EBufferFlags::AccelerationStructureStorage,
			.mSize = sizeInfo.accelerationStructureSize,
			.mName = builder.mName
		};
		tlas->mBuffer = CreateBuffer(bufferBuilder);
		const Buffer* storageBuffer = AccessBuffer(tlas->mBuffer);

		// Create TLAS
		vk::AccelerationStructureCreateInfoKHR createInfo = {};
		createInfo.buffer = storageBuffer->mVkBuffer;
		createInfo.size = sizeInfo.accelerationStructureSize;
		createInfo.type = vk::AccelerationStructureTypeKHR::eTopLevel;

		CHECK_VULKAN_RESULT(tlas->mVkAccelerationStructure, mVkDevice.createAccelerationStructureKHR(createInfo));
		SetResourceName(tlas->mVkAccelerationStructure, tlas->mName);

		tlas->mDeviceAddress = mVkDevice.getAccelerationStructureAddressKHR(tlas->mVkAccelerationStructure);
		TURBO_CHECK(tlas->mDeviceAddress != 0)

		mBindlessResourcesToUpdate.emplace_back(EResourceType::TLAS, handle.GetIndex(), handle);

		return handle;
	}

	void GPUDevice::CreateCommandBuffer(VkCommandPool mVkCommandPool, FName mName, CommandBuffer* OutCommandBuffer)
	{
		const VkCommandBufferAllocateInfo allocateInfo = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			.pNext = nullptr,
			.commandPool = vkCommandPool,
			.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			.commandBufferCount = 1,
		};

		TURBO_CHECK(OutCommandBuffer)
		&OutCommandBuffer = {
			.mGpu = this,
			.mName = builder.mName,
		};

		vkAllocateCommandBuffers(mVkDevice, &allocateInfo, &OutCommandBuffer->mVkCommandBuffer);
		SetResourceName(VK_OBJECT_TYPE_COMMAND_BUFFER, (u64)OutCommandBuffer->mVkCommandBuffer, OutCommandBuffer.mName);
	}

	AccelerationStructureSizeInfo GPUDevice::CalculateTLASSize(const TLASBuilder& builder) const
	{
		vk::AccelerationStructureGeometryInstancesDataKHR instancesData = {};
		instancesData.arrayOfPointers = false;
		instancesData.data = nullptr;

		vk::AccelerationStructureGeometryKHR geometry = {};
		geometry.geometryType = vk::GeometryTypeKHR::eInstances;
		geometry.geometry.instances = instancesData;

		vk::AccelerationStructureBuildGeometryInfoKHR geometryInfo = {};
		geometryInfo.type = vk::AccelerationStructureTypeKHR::eTopLevel;
		geometryInfo.geometryCount = 1;
		geometryInfo.pGeometries = &geometry;

		const vk::AccelerationStructureBuildSizesInfoKHR sizeInfo = mVkDevice.getAccelerationStructureBuildSizesKHR(
			vk::AccelerationStructureBuildTypeKHR::eDevice,
			geometryInfo,
			builder.mNumInstances
		);

		return {
			.mAccelerationStructureSize = sizeInfo.accelerationStructureSize,
			.mBuildScratchSize = sizeInfo.buildScratchSize,
			.mUpdateScratchSize = sizeInfo.updateScratchSize
		};
	}
	void GPUDevice::ResetDescriptorPool(THandle<DescriptorPool> descriptorPoolHandle)
	{
		TRACE_ZONE_SCOPED()

		DescriptorPool* descriptorPool = AccessDescriptorPool(descriptorPoolHandle);
		TURBO_CHECK(descriptorPool)

		CHECK_VULKAN_HPP(mVkDevice.resetDescriptorPool(descriptorPool->mVkDescriptorPool));

		for (const THandle<FDescriptorSet>& descriptorSet : descriptorPool->mDescriptorSets)
		{
			mDescriptorSetPool.Release(descriptorSet);
		}

		descriptorPool->mDescriptorSets.clear();
	}

	void GPUDevice::DestroyBuffer(THandle<Buffer> handle)
	{
		const Buffer* buffer = AccessBuffer(handle);
		TURBO_CHECK(buffer);

		TURBO_LOG(LogGPUDevice, Display, "Destroying {} buffer.", buffer->mName);

		FBufferDestroyer destroyer;
		destroyer.mHandle = handle;
		destroyer.mVkBuffer = buffer->mVkBuffer;
		destroyer.mAllocation = buffer->mAllocation;

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.RequestDestroy(destroyer);
	}

	void GPUDevice::DestroyTexture(THandle<Texture> handle)
	{
		const Texture* texture = AccessTexture(handle);
		TURBO_CHECK(texture)

		TURBO_LOG(LogGPUDevice, Display, "Destroying {} texture.", texture->mName);

		FTextureDestroyer destroyer = {};
		destroyer.mHandle = handle;
		destroyer.mImage = texture->mVkImage;
		destroyer.mImageView = texture->mVkImageView;
		destroyer.mImageAllocation = texture->mAllocation;

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.RequestDestroy(destroyer);
	}

	void GPUDevice::DestroySampler(THandle<Sampler> handle)
	{
		const Sampler* sampler = AccessSampler(handle);
		TURBO_CHECK(sampler)

		TURBO_LOG(LogGPUDevice, Display, "Destroying {} sampler.", sampler->mName);

		FSamplerDestroyer destroyer = {};
		destroyer.mHandle = handle;
		destroyer.mVkSampler = sampler->mVkSampler;

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.RequestDestroy(destroyer);
	}

	void GPUDevice::DestroyPipeline(THandle<Pipeline> handle)
	{
		const Pipeline* pipeline = AccessPipeline(handle);
		TURBO_CHECK(pipeline);

		FPipelineDestroyer destroyer = {};
		destroyer.mPipeline = pipeline->mVkPipeline;
		destroyer.mLayout = pipeline->mVkLayout;
		destroyer.mHandle = handle;

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.RequestDestroy(destroyer);

		DestroyShaderState(pipeline->mShaderState);
	}

	void GPUDevice::DestroyDescriptorPool(THandle<DescriptorPool> handle)
	{
		const DescriptorPool* descriptorPool = AccessDescriptorPool(handle);
		TURBO_CHECK(descriptorPool)

		FDescriptorPoolDestroyer destroyer = {};
		destroyer.mVkDescriptorPool = descriptorPool->mVkDescriptorPool;
		destroyer.mhandle = handle;

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.RequestDestroy(destroyer);
	}

	void GPUDevice::DestroyDescriptorSetLayout(THandle<DescriptorSetLayout> handle)
	{
		const DescriptorSetLayout* layout = AccessDescriptorSetLayout(handle);
		TURBO_CHECK(layout)

		FDescriptorSetLayoutDestroyer destroyer = {};
		destroyer.mVkLayout = layout->mVkLayout;
		destroyer.mHandle = layout->mHandle;

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.RequestDestroy(destroyer);
	}

	void GPUDevice::DestroyShaderState(THandle<ShaderState> handle)
	{
		const ShaderState* shaderState = AccessShaderState(handle);
		TURBO_CHECK(shaderState)

		FShaderStateDestroyer destroyer = {};
		destroyer.mHandle = handle;
		destroyer.mNumActiveShaders = shaderState->mNumActiveShaders;

		for (u32 shaderId = 0; shaderId < shaderState->mNumActiveShaders; ++shaderId)
		{
			destroyer.mModules[shaderId] = shaderState->mShaderStageCrateInfo[shaderId].module;
		}

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.RequestDestroy(destroyer);
	}

	void GPUDevice::DestroyBLAS(THandle<BLAS> handle)
	{
      BLAS* blas = mBLASPool.Get(handle);
      TURBO_CHECK(blas)

      DestroyAccelerationStructure(handle, blas);
	}

	void GPUDevice::DestroyTLAS(THandle<TLAS> handle)
	{
      TLAS* tlas = mTLASPool.Get(handle);
      TURBO_CHECK(tlas)

      DestroyAccelerationStructure(handle, tlas);
	}

	void GPUDevice::DestroyAccelerationStructure(FHandle handle, AccelerationStructure* accelerationStructure)
	{
		TURBO_CHECK(handle.IsValid())

		FAccelerationStructureDestroyer destroyer = {};
		destroyer.mAccelerationStructure = accelerationStructure->mVkAccelerationStructure;
		destroyer.mBuffer = accelerationStructure->mBuffer;
		destroyer.mHandle = handle;
		destroyer.mType = accelerationStructure->mType;

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.RequestDestroy(destroyer);
	}

	void GPUDevice::AddOnDestroyCallback(OnDestroyEvent::Delegate&& delegate)
	{
		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		frameData.mDestroyQueue.OnDestroy().Add(std::move(delegate));
	}

	std::array<FName, kMaxSwapChainImages> CreateSwapChainTexturesNames()
	{
		std::array<FName, kMaxSwapChainImages> result;
		for (u32 textureId = 0; textureId < result.size(); ++textureId)
		{
			result[textureId] = FName(fmt::format("SwapchainTexture_{}", textureId));
		}

		return result;
	}

	vkb::Swapchain GPUDevice::CreateSwapchain(glm::uint2 newFramebufferSize)
	{
		TURBO_CHECK(mVkWindowSurface)

		mFramebufferSize = newFramebufferSize;

		if (glm::length2(glm::float2(mViewportSize)) < TURBO_SMALL_NUMBER)
		{
			mViewportSize = mFramebufferSize;
		}

		TURBO_LOG(LogGPUDevice, Info, "Creating swapchain of size: {}", mFramebufferSize);

		vkb::SwapchainBuilder swapchainBuilder {mVkPhysicalDevice, mVkDevice, mVkWindowSurface};
		vkb::Result<vkb::Swapchain> buildSwapchainResult = swapchainBuilder
			.set_desired_present_mode(static_cast<VkPresentModeKHR>(GetBestPresentMode()))
			.set_desired_format(vk::SurfaceFormatKHR{ vk::Format::eB8G8R8A8Srgb, vk::ColorSpaceKHR::eSrgbNonlinear })
			.set_desired_extent(mFramebufferSize.x, mFramebufferSize.y)
			.add_image_usage_flags( static_cast<VkImageUsageFlags>(vk::ImageUsageFlagBits::eTransferDst))
			.build();

		TURBO_CHECK_MSG(buildSwapchainResult, "Cannot construct Swapchain. Reason: {}", buildSwapchainResult.error().message())

		vkb::Swapchain builtSwapchain = buildSwapchainResult.value();
		mVkSwapchain = builtSwapchain;
		mVkSurfaceFormat = { builtSwapchain.image_format, builtSwapchain.color_space };
		mPresentMode = static_cast<vk::PresentModeKHR>(builtSwapchain.present_mode);

		TURBO_LOG(LogGPUDevice, Info, "Selected present mode: {}", magic_enum::enum_name(mPresentMode));

		const std::vector<VkImage> builtImages = builtSwapchain.get_images().value();
		const std::vector<VkImageView> builtImageViews = builtSwapchain.get_image_views().value();

		vk::SemaphoreCreateInfo semaphoreCreateInfo = VkInit::SemaphoreCreateInfo();

		mNumSwapChainImages = builtSwapchain.image_count;
		TURBO_CHECK(mNumSwapChainImages <= kMaxSwapChainImages);

		for (u32 imageId = 0; imageId < mNumSwapChainImages; ++imageId)
		{
			THandle<Texture> handle = mTexturePool.Acquire();
			Texture* texture = mTexturePool.Get(handle);
			*texture = {};
			texture->mVkImage = builtImages[imageId];
			texture->mVkImageView = builtImageViews[imageId];

			texture->mFormat = mVkSurfaceFormat.format;

			texture->mWidth = mFramebufferSize.x;
			texture->mHeight = mFramebufferSize.y;

			texture->mHandle = handle;

			static const std::array<FName, kMaxSwapChainImages> swapChainTextureNames = CreateSwapChainTexturesNames();
			texture->mName = swapChainTextureNames[imageId];
			SetResourceName(texture->mVkImage, texture->mName);
			SetResourceName(texture->mVkImageView, texture->mName);

			mSwapChainTextures[imageId] = handle;

			CHECK_VULKAN_RESULT(mSubmitSemaphores[imageId], mVkDevice.createSemaphore(semaphoreCreateInfo));
		}

		return builtSwapchain;
	}

	void GPUDevice::CreateVulkanMemoryAllocator()
	{
	}

	void GPUDevice::CreateFrameDatas()
	{
		TURBO_LOG(LogGPUDevice, Info, "Creating frames data")

		const vk::FenceCreateInfo fenceCreateInfo = VulkanInitializers::FenceCreateInfo(vk::FenceCreateFlagBits::eSignaled);
		const vk::SemaphoreCreateInfo semaphoreCreateInfo = VulkanInitializers::SemaphoreCreateInfo();

		for (u32 frameDataId = 0; frameDataId < mFrameDatas.size(); ++frameDataId)
		{
			BufferedFrameData& frameData = mFrameDatas[frameDataId];

			CHECK_VULKAN_RESULT(frameData.mCommandBufferExecutedFence, mVkDevice.createFence(fenceCreateInfo));
			CHECK_VULKAN_RESULT(frameData.mImageAcquiredSemaphore, mVkDevice.createSemaphore(semaphoreCreateInfo));

			frameData.mVkCommandPool = CreateCommandPool(mVkGraphicsQueueFamilyIndex);
			frameData.mMainCommandBuffer = CreateCommandBuffer({
				.mVkCommandPool = frameData.mVkCommandPool,
				.mName = FName(fmt::format("Frame{}", frameDataId))
			});
		}
	}

	vk::PresentModeKHR GPUDevice::GetBestPresentMode(bool bVSync)
	{
		TURBO_CHECK(mVkWindowSurface)

		std::vector<vk::PresentModeKHR> supportedModes;
		CHECK_VULKAN_RESULT(supportedModes, mVkPhysicalDevice.getSurfacePresentModesKHR(mVkWindowSurface));

		if (bVSync)
		{
			if (std::ranges::find(supportedModes, vk::PresentModeKHR::eImmediate) != supportedModes.end())
			{
				return vk::PresentModeKHR::eImmediate;
			}
		}

		if (std::ranges::find(supportedModes, vk::PresentModeKHR::eMailbox) != supportedModes.end())
		{
			return vk::PresentModeKHR::eMailbox;
		}

		return vk::PresentModeKHR::eFifo;
	}

	void GPUDevice::ResizeSwapChain(glm::uint2 newFramebufferSize)
	{
		WaitIdle();

		DestroySwapChain();
		CreateSwapchain(newFramebufferSize);

		mbRequestedSwapchainResize = false;
	}

	void GPUDevice::Shutdown(Engine* engine)
	{
		CHECK_VULKAN_HPP(mVkDevice.waitIdle())

		TURBO_LOG(LogGPUDevice, Info, "Starting Gpu Device shutdown.")

		DestroyBindlessResources();
		DestroyImmediateCommands();
		DestroyFrameDatas();
		DestroySwapChain();

		IShaderCompiler::Get().Destroy();

#if TURBO_BUILD_DEVELOPMENT
		/* Check are all textures and buffers destroyed */
		for (u32 i = 0; i < mTexturePool.Size(); ++i)
		{
		   TURBO_CHECK_MSG(mTexturePool.mUsed[i] == false, "Texture `{}` was not freed.", mTexturePool.mData[i].mName)
		}
		for (u32 i = 0; i < mBufferPool.Size(); ++i)
		{
		   TURBO_CHECK_MSG(mBufferPool.mUsed[i] == false, "Buffer `{}` was not freed.", mBufferPool.mData[i].mName)
		}

#endif // TURBO_BUILD_DEVELOPMENT

#if WITH_PROFILER
		if (mTraceGpuCtx)
		{
			TRACE_DESTROY_GPU_CTX(mTraceGpuCtx);
		}
#endif // WITH_PROFILER

		if (mVmaAllocator)
		{
			mVmaAllocator.destroy();
		}

		if (mVkDevice)
		{
			mVkDevice.destroy();
		}

		// TODO(SS): Move this to the window
		engine->mWindow->DestroyVulkanSurface(mVkInstance);

		if (mVkInstance)
		{
#if WITH_VALIDATION_LAYERS
			mVkInstance.destroyDebugUtilsMessengerEXT(mVkDebugUtilsMessenger);
#endif // TURBO_BUILD_SHIPPING
			mVkInstance.destroy();
		}
	}

	bool GPUDevice::BeginFrame(Engine* engine)
	{
		TRACE_ZONE_SCOPED()

		mArena.Clear();

		if (mbRequestedSwapchainResize)
		{
			ResizeSwapChain(engine->mWindow->GetFrameBufferSize());
		}

		BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];

		// Wait for previous frame fence, and reset it
		const vk::Fence renderCompleteFence = frameData.mCommandBufferExecutedFence;
		CHECK_VULKAN_HPP(mVkDevice.waitForFences({renderCompleteFence}, vk::True, kMaxTimeout));

		frameData.mDestroyQueue.Flush(*this);

		// Acquire next swapchain image
		const vk::Semaphore imageAcquiredSemaphore = frameData.mImageAcquiredSemaphore;

		vk::Result acquireImageResult;
		std::tie(acquireImageResult, mCurrentSwapchainImageIndex) =
			mVkDevice.acquireNextImageKHR(mVkSwapchain, kMaxTimeout, imageAcquiredSemaphore, nullptr);

		if (acquireImageResult == vk::Result::eErrorOutOfDateKHR)
		{
			mbRequestedSwapchainResize = true;
			return false;
		}

		CHECK_VULKAN_HPP(mVkDevice.resetFences({renderCompleteFence}));
		CHECK_VULKAN_HPP(mVkDevice.resetCommandPool(frameData.mVkCommandPool));

		frameData.mMainCommandBuffer->Begin();

		return true;
	}

	bool GPUDevice::PresentFrame()
	{
		TRACE_ZONE_SCOPED()

		const BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];

		CommandBuffer& cmd = *frameData.mMainCommandBuffer;
		TRACE_GPU_COLLECT(mTraceGpuCtx, cmd);

		cmd.End();

		UpdateBindlessResources();

		// Submit command buffer
		const vk::Semaphore submitSemaphore = mSubmitSemaphores[mCurrentSwapchainImageIndex];

		const vk::CommandBufferSubmitInfo bufferSubmitInfo = cmd.CreateSubmitInfo();
		const vk::SemaphoreSubmitInfo waitSemaphore = VkInit::SemaphoreSubmitInfo(frameData.mImageAcquiredSemaphore, vk::PipelineStageFlagBits2::eColorAttachmentOutput);
		const vk::SemaphoreSubmitInfo signalSemaphore = VkInit::SemaphoreSubmitInfo(submitSemaphore, vk::PipelineStageFlagBits2::eAllGraphics);
		const vk::SubmitInfo2 submitInfo = VkInit::SubmitInfo(bufferSubmitInfo, &signalSemaphore, &waitSemaphore);
		TRACE_ZONE(QueueSubmit, "Vulkan Queue Submit (Wait for GPU)")
		CHECK_VULKAN_HPP(mVkGraphicsQueue.submit2(1, &submitInfo, frameData.mCommandBufferExecutedFence));
		TRACE_ZONE_END(QueueSubmit)

		// Present swapchain texture
		VkPresentInfoKHR presentInfo = {};
		result.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
		result.pNext = nullptr;

		result.swapchainCount = 1;
		result.pSwapchains = &swapChain;
		result.waitSemaphoreCount = 1;
		result.pWaitSemaphores = &waitSemaphore;
		result.pImageIndices = &imageIndex;

		TRACE_ZONE(VKPresent, "Vulkan Present Frame")
		const vk::Result presentResult = mVkGraphicsQueue.presentKHR(&presentInfo);
		TRACE_ZONE_END(VKPresent)

		if (presentResult == vk::Result::eErrorOutOfDateKHR || presentResult == vk::Result::eSuboptimalKHR)
		{
			mbRequestedSwapchainResize = true;
			return false;
		}

		CHECK_VULKAN_HPP_MSG(presentResult, "Cannot present swapchain image.");

		TURBO_CHECK(mNumSwapChainImages > 0)
		mFrameInFlight = (mFrameInFlight + 1) % kMaxFramesInFlight;
		++mNumRenderedFrames;

		return true;
	}

	vk::CommandPool GPUDevice::GetCommandPool() const
	{
		return mFrameDatas[mBufferedFrameId].mVkCommandPool;
	}

	CommandBuffer& GPUDevice::GetMainCommandBuffer() const
	{
		return *mFrameDatas[mBufferedFrameId].mMainCommandBuffer;
	}

   THandle<Texture> GPUDevice::GetPresentImage() const
   {
       return mSwapChainImages[mFrameInFlight];
   }

	void GPUDevice::UpdateBindlessResources()
	{
		TRACE_ZONE_SCOPED()

		// todo: sort `mBindlessTexturesToUpdate` to reduce memory jumps (?)
		std::vector<vk::WriteDescriptorSet> descriptorWrites;
		descriptorWrites.reserve(mBindlessResourcesToUpdate.size() * 2);

		const DescriptorSet* targetDescriptorSet = AccessDescriptorSet(mBindlessResourcesSet);

		std::vector<vk::DescriptorImageInfo> imageBindings;
		imageBindings.reserve(mBindlessResourcesToUpdate.size() * 2);

		vk::WriteDescriptorSet writeDescriptorSet = {};
		writeDescriptorSet.descriptorCount = 1;
		writeDescriptorSet.dstSet = targetDescriptorSet->mVkDescriptorSet;

		for (const FBindlessResourceUpdateRequest& request : mBindlessResourcesToUpdate)
		{
			writeDescriptorSet.dstArrayElement = request.mBindingIndex;

			switch (request.mType)
			{
			case EResourceType::RWTexture:
				{
					const Texture* textureToBind = AccessTexture(THandle<Texture>(request.mHandle));
					writeDescriptorSet.descriptorType = vk::DescriptorType::eStorageImage;
					writeDescriptorSet.dstBinding = BindlessResourcesBindings::kStorageImage;

					vk::DescriptorImageInfo& imageBinding = imageBindings.emplace_back();
					imageBinding.imageView = textureToBind->mVkImageView;
					imageBinding.imageLayout = vk::ImageLayout::eGeneral;
					imageBinding.sampler = nullptr;

					writeDescriptorSet.setImageInfo(imageBinding);

					descriptorWrites.push_back(writeDescriptorSet);

					break;
				}
			case EResourceType::Texture:
				{
					const Texture* textureToBind = AccessTexture(THandle<Texture>(request.mHandle));
					writeDescriptorSet.descriptorType = vk::DescriptorType::eSampledImage;
					writeDescriptorSet.dstBinding = BindlessResourcesBindings::kSampledImage;

					vk::DescriptorImageInfo& imageBinding = imageBindings.emplace_back();
					imageBinding.imageView = textureToBind->mVkImageView;
					imageBinding.imageLayout = vk::ImageLayout::eShaderReadOnlyOptimal;
					imageBinding.sampler = nullptr;

					writeDescriptorSet.setImageInfo(imageBinding);

					descriptorWrites.push_back(writeDescriptorSet);

					break;
				}
			case EResourceType::Sampler:
				{
					const FSampler* samplerToBind = AccessSampler(THandle<FSampler>(request.mHandle));
					writeDescriptorSet.descriptorType = vk::DescriptorType::eSampler;
					writeDescriptorSet.dstBinding = BindlessResourcesBindings::kSampler;

					vk::DescriptorImageInfo& samplerBinding = imageBindings.emplace_back();
					samplerBinding.imageLayout = vk::ImageLayout::eUndefined;
					samplerBinding.imageView = nullptr;
					samplerBinding.sampler = samplerToBind->mVkSampler;

					writeDescriptorSet.setImageInfo(samplerBinding);

					descriptorWrites.push_back(writeDescriptorSet);

					break;
				}
			case Turbo::EResourceType::TLAS:
				{
					const FTLAS* asToBind = AccessTLAS(THandle<FTLAS>(request.mHandle));
					writeDescriptorSet.descriptorType = vk::DescriptorType::eAccelerationStructureKHR;
					writeDescriptorSet.dstBinding = BindlessResourcesBindings::kTLAS;

					auto* asWrite = Memory::AllocateDefaulted<vk::WriteDescriptorSetAccelerationStructureKHR>(&mPerFrameArena);
               asWrite->accelerationStructureCount = 1;
               asWrite->pAccelerationStructures = &asToBind->mVkAccelerationStructure;

					writeDescriptorSet.pNext = asWrite;

					descriptorWrites.push_back(writeDescriptorSet);
					break;
				}
			default: ;
			}
		}

		if (descriptorWrites.empty() == false)
		{
			mVkDevice.updateDescriptorSets(descriptorWrites.size(), descriptorWrites.data(), 0, nullptr);
		}

		mBindlessResourcesToUpdate.clear();
	}

	void GPUDevice::WaitIdle() const
	{
		TRACE_ZONE_SCOPED()
		CHECK_VULKAN_HPP(mVkDevice.waitIdle());
	}

	void GPUDevice::ImmediateSubmitBegin()
	{
   	TRACE_ZONE_SCOPED_N("Immediate submit")

   	CHECK_VULKAN_HPP(mVkDevice.resetFences({mImmediateCommandsFence}));
   	CHECK_VULKAN_HPP(mVkDevice.resetCommandPool(mImmediateCommandsPool));

   	mImmediateCommandsBuffer->Begin();
	}

	void GPUDevice::ImmediateSubmitEnd()
	{
   	mImmediateCommandsBuffer->End();

   	const vk::CommandBufferSubmitInfo bufferSubmitInfo = mImmediateCommandsBuffer->CreateSubmitInfo();
   	const vk::SubmitInfo2 submitInfo = VkInit::SubmitInfo(bufferSubmitInfo, nullptr, nullptr);

   	CHECK_VULKAN_HPP(mVkGraphicsQueue.submit2(1, &submitInfo, mImmediateCommandsFence));
   	CHECK_VULKAN_HPP(mVkDevice.waitForFences({mImmediateCommandsFence}, vk::True, kDefaultTimeout));
	}

	void GPUDevice::SubmitMainCommandBufferAndWaitIdle()
	{
		TRACE_ZONE_SCOPED()

		const BufferedFrameData& frameData = mFrameDatas[mBufferedFrameId];
		CommandBuffer& cmd = *frameData.mMainCommandBuffer;
		cmd.End();

		const vk::CommandBufferSubmitInfo cmdSubmitInfo = cmd.CreateSubmitInfo();
		vk::SubmitInfo2 submitInfo = VkInit::SubmitInfo(cmdSubmitInfo, nullptr, nullptr);

		CHECK_VULKAN_HPP(mVkGraphicsQueue.submit2(1, &submitInfo, frameData.mCommandBufferExecutedFence))
		CHECK_VULKAN_HPP(mVkDevice.waitForFences({frameData.mCommandBufferExecutedFence}, vk::True, kMaxTimeout));
		CHECK_VULKAN_HPP(mVkDevice.resetFences({frameData.mCommandBufferExecutedFence}));

		cmd.Begin();

		// CHECK_VULKAN_HPP(mVkDevice.waitIdle())
	}

	void GPUDevice::DestroySwapChain()
	{
		mVkDevice.destroySwapchainKHR(mVkSwapchain);

		for (u32 imageId = 0; imageId < mNumSwapChainImages; ++imageId)
		{
			Texture* texture = AccessTexture(mSwapChainTextures[imageId]);
			mVkDevice.destroyImageView(texture->mVkImageView);
			mTexturePool.Release(mSwapChainTextures[imageId]);

			mVkDevice.destroySemaphore(mSubmitSemaphores[imageId]);
		}

		for (u32 imageId = 0; imageId < kMaxSwapChainImages; ++imageId)
		{
			mSwapChainTextures[imageId].Reset();
		}

		mNumSwapChainImages = 0;
	}

	void GPUDevice::DestroyFrameDatas()
	{
		TURBO_LOG(LogGPUDevice, Info, "Destroying frames data")

		for (FBufferedFrameData& frameData : mFrameDatas)
		{
			if (frameData.mCommandBufferExecutedFence)
			{
				mVkDevice.destroyFence(frameData.mCommandBufferExecutedFence);
				frameData.mCommandBufferExecutedFence = nullptr;
			}

			if (frameData.mImageAcquiredSemaphore)
			{
				mVkDevice.destroySemaphore(frameData.mImageAcquiredSemaphore);
				frameData.mImageAcquiredSemaphore = nullptr;
			}

			CHECK_VULKAN_HPP(mVkDevice.resetCommandPool(frameData.mVkCommandPool));
			mVkDevice.destroyCommandPool(frameData.mVkCommandPool);
		}

		FlushDestroyQueues();
	}

	void GPUDevice::DestroyImmediateCommands()
	{
		if (mImmediateCommandsFence)
		{
			mVkDevice.destroyFence(mImmediateCommandsFence);
		}

		if (mImmediateCommandsPool)
		{
			CHECK_VULKAN_HPP(mVkDevice.resetCommandPool(mImmediateCommandsPool));
			mVkDevice.destroyCommandPool(mImmediateCommandsPool);
			mImmediateCommandsBuffer = nullptr;
		}
	}

	void GPUDevice::DestroyBindlessResources()
	{
		DestroyDescriptorSetLayout(mBindlessResourcesLayout);
		DestroyDescriptorPool(mBindlessResourcesPool);

		mBindlessResourcesLayout.Reset();
		mBindlessResourcesPool.Reset();
		mBindlessResourcesSet.Reset();
	}

	void GPUDevice::FlushDestroyQueues()
	{
		for (FBufferedFrameData& frameData : mFrameDatas)
		{
			frameData.mDestroyQueue.Flush(*this);
		}
	}

	void GPUDevice::UploadTextureUsingStagingBuffer(THandle<Texture> handle, std::span<const u8> data)
	{
		// Create staging buffer
		const BufferBuilder stagingBufferBuilder = BufferBuilder::CreateStagingBuffer(data.size());

		const THandle<Buffer> stagingBuffer = CreateBuffer(stagingBufferBuilder);
		void* stagingMappedAddress = AccessBuffer(stagingBuffer)->mMappedAddress;
		std::memcpy(stagingMappedAddress, data.data(), data.size_bytes());

		// copy buffer to image
		ImmediateSubmit([&](CommandBuffer* cmd)
		{
			cmd->TransitionImage(handle, vk::ImageLayout::eUndefined, vk::ImageLayout::eTransferDstOptimal);
			cmd->CopyBufferToTexture(stagingBuffer, handle, 0, 0);
			cmd->TransitionImage(handle, vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eShaderReadOnlyOptimal);
		});

		DestroyBuffer(stagingBuffer);
	}

	void GPUDevice::SetResourceName(VkObjectType type, u64 handle, const char* name)
	{
#if WITH_DEBUG_RENDERING_FEATURES
		VkDebugUtilsObjectNameInfoEXT nameInfo = {
			.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT,
			.pNext = nullptr,

			.objectType = type,
			.objectHandle = handle,
			.pObjectName = name,
		};
      vkSetDebugUtilsObjectNameEXT(mVkDevice, nameInfo);
#endif // WITH_DEBUG_RENDERING_FEATURES
	}

	void GPUDevice::DestroyBufferImmediate(const FBufferDestroyer& destroyer)
	{
		mVmaAllocator.destroyBuffer(destroyer.mVkBuffer, destroyer.mAllocation);
		mBufferPool.Release(destroyer.mHandle);
	}

	void GPUDevice::DestroyTextureImmediate(const FTextureDestroyer& destroyer)
	{
		mVmaAllocator.destroyImage(destroyer.mImage, destroyer.mImageAllocation);
		mVkDevice.destroyImageView(destroyer.mImageView);
		mTexturePool.Release(destroyer.mHandle);
	}

	void GPUDevice::DestroySamplerImmediate(const FSamplerDestroyer& destroyer)
	{
		mVkDevice.destroySampler(destroyer.mVkSampler);
		mSamplerPool.Release(destroyer.mHandle);
	}

	void GPUDevice::DestroyPipelineImmediate(const FPipelineDestroyer& destroyer)
	{
		// Remember to update also pipeline recreation code.
		mVkDevice.destroyPipelineLayout(destroyer.mLayout);
		mVkDevice.destroyPipeline(destroyer.mPipeline);

		Pipeline* pipeline = AccessPipeline(destroyer.mHandle);
		delete pipeline->mPipelineBuilder;
		pipeline->mPipelineBuilder = nullptr;

		mPipelinePool.Release(destroyer.mHandle);
	}

	void GPUDevice::DestroyDescriptorPoolImmediate(const FDescriptorPoolDestroyer& destroyer)
	{
		ResetDescriptorPool(destroyer.mhandle);
		mVkDevice.destroyDescriptorPool(destroyer.mVkDescriptorPool);
		mDescriptorPoolPool.Release(destroyer.mhandle);
	}

	void GPUDevice::DestroyDescriptorSetLayoutImmediate(const FDescriptorSetLayoutDestroyer& destroyer)
	{
		mVkDevice.destroyDescriptorSetLayout(destroyer.mVkLayout);
		mDescriptorSetLayoutPool.Release(destroyer.mHandle);
	}

	void GPUDevice::DestroyShaderStateImmediate(const FShaderStateDestroyer& destroyer)
	{
		for (u32 shaderId = 0; shaderId < destroyer.mNumActiveShaders; ++shaderId)
		{
			mVkDevice.destroyShaderModule(destroyer.mModules[shaderId]);
		}

		mShaderStatePool.Release(destroyer.mHandle);
	}

	void GPUDevice::DestroyAccelerationStructureImmediate(const FAccelerationStructureDestroyer& destroyer)
	{
		const Buffer* storageBuffer = AccessBuffer(destroyer.mBuffer);

		mVkDevice.destroyAccelerationStructureKHR(destroyer.mAccelerationStructure);

		FBufferDestroyer bufferDestroyer = {};
		bufferDestroyer.mVkBuffer = storageBuffer->mVkBuffer;
		bufferDestroyer.mAllocation = storageBuffer->mAllocation;
		bufferDestroyer.mHandle = destroyer.mBuffer;

		DestroyBufferImmediate(bufferDestroyer);

		switch (destroyer.mType)
		{
		case Turbo::EAccelerationStructureType::BLAS:
   		mBLASPool.Release(THandle<FBLAS>(destroyer.mHandle));
			break;
		case Turbo::EAccelerationStructureType::TLAS:
   		mTLASPool.Release(THandle<FTLAS>(destroyer.mHandle));
			break;
		InvalidDefaultCase;
		}
	}

	VkBool32 GPUDevice::ValidationLayerCallback(
		VkDebugUtilsMessageSeverityFlagBitsEXT messageSeverity,
		VkDebugUtilsMessageTypeFlagsEXT messageType,
		const VkDebugUtilsMessengerCallbackDataEXT* callbackData,
		void* userData
		)
	{
		if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_VERBOSE_BIT_EXT)
		{
			TURBO_LOG(LogGPUDevice, Display, "{}", callbackData->pMessage)
		}
		else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_INFO_BIT_EXT)
		{
			// Messages with info severity are very verbose, so I reduced its verbosity to display.
			TURBO_LOG(LogGPUDevice, Display, "{}", callbackData->pMessage)
		}
		else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT)
		{
			TURBO_LOG(LogGPUDevice, Warn, "{}", callbackData->pMessage)
		}
		else if (messageSeverity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT)
		{
			TURBO_LOG(LogGPUDevice, Error, "{}", callbackData->pMessage)
			TURBO_DEBUG_BREAK();
		}

		return VK_FALSE;
	}

} // Turbo
