#include "Layers/ImGUILayer.h"

#include "Assets/EngineResources.h"
#include "Core/Engine.h"
#include "Core/FileSystem.h"
#include "Core/Window.h"
#include "Graphics/GPUDevice.h"
#include "Graphics/RenderGraph/RenderGraph.h"
#include "UserInterface/UserInterfaceHelpers.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_vulkan.h"
#include "imgui.h"

namespace Turbo
{
	void ImGuiLayer::OnSDLEvent(Window* window, SDL_Event* sdlEvent)
	{
		if (sdlEvent->type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED)
		{
			ImGui::GetStyle().ScaleAllSizes(window->GetDisplayScale());
		}

		ImGui_ImplSDL3_ProcessEvent(sdlEvent);
	}

	ImGuiTexture& ImGuiLayer::FindOrRegisterTexture(THandle<Texture> textureHandle)
	{
		auto findTexturePredicate = [textureHandle](const ImGuiTexture& imGuiTexture)
		{
			return imGuiTexture.mTexture == textureHandle;
		};

		if (const auto foundIt = std::ranges::find_if(mTextures.begin(), mTextures.end(), findTexturePredicate);
			foundIt != mTextures.end())
		{
			return *foundIt;
		}

		mTextures.push_back({.mTexture = textureHandle});

		return mTextures.back();
	}

	void ImGuiLayer::Init(Engine* engine)
	{
		GPUDevice* gpu = engine->mGPU;
		Window* window = engine->mWindow;

		// TODO(SS): Remove when we get rid of the std::vector
		mTextures = {};

		ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO();
		io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
		io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
		io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;

		const static std::string kConfigPath = FileSystem::PathCombine(FileSystem::kConfigPath, "ImGui.ini");
		const static std::string kLogPath = FileSystem::PathCombine(FileSystem::kConfigPath, "ImGui.txt");

		io.IniFilename = kConfigPath.c_str();
		io.LogFilename = kLogPath.c_str();

		ImGui_ImplSDL3_InitForVulkan(window->GetWindow());

		ImGui_ImplVulkan_InitInfo initInfo = {};
		initInfo.Instance = gpu->mVkInstance;
		initInfo.PhysicalDevice = gpu->mVkPhysicalDevice;
		initInfo.Device = gpu->mVkDevice;
		initInfo.Queue = gpu->mVkGraphicsQueue;
		initInfo.DescriptorPoolSize = 128;
		initInfo.MinImageCount = 2;
		initInfo.ImageCount = gpu->mNumSwapChainImages;
		initInfo.UseDynamicRendering = true;

		initInfo.CheckVkResultFn = [](VkResult result)
		{
			CHECK_VULKAN(result);
		};
		// dynamic rendering parameters for imgui to use
		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo = {.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;

		// TODO(SS): Replace with getter
		const Texture* presentTexture = gpu->AccessTexture(gpu->mSwapChainImages[0]);
		VkFormat presentTextureFormat = static_cast<VkFormat>(presentTexture->mFormat);
		initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &presentTextureFormat;

		initInfo.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

		auto LoaderFunction = [](const char* functionName, void* userData)
		{
			const GPUDevice* gpuDevice = static_cast<GPUDevice*>(userData);
			return vkGetInstanceProcAddr(gpuDevice->mVkInstance, functionName);
		};

		ImGui_ImplVulkan_LoadFunctions(kVulkanVersion, LoaderFunction, gpu);
		ImGui_ImplVulkan_Init(&initInfo);

		window->OnSDLEvent.AddRaw(this, &ImGuiLayer::OnSDLEvent);

		ImFont* firaCodeImFont = io.Fonts->AddFontFromFileTTF("Content/Fonts/FiraCode/FiraCode-Regular.ttf");

		ImFontConfig nerdFontConfig;
		nerdFontConfig.MergeMode = true;
		nerdFontConfig.GlyphMinAdvanceX = 13.0f;
		io.Fonts->AddFontFromFileTTF("Content/Fonts/NerdFont/FiraCodeNerdFontPropo-Regular.ttf", 13.f, &nerdFontConfig);
		io.Fonts->Build();

		ImGui::PushFont(firaCodeImFont, 13);

		ImGui::GetStyle().ScaleAllSizes(window->GetDisplayScale());
	}

	void ImGuiLayer::Shutdown(Engine* engine)
	{
		engine->mWindow->OnSDLEvent.RemoveObject(this);
		engine->mGPU->WaitIdle();

		ImGui_ImplSDL3_Shutdown();
		ImGui_ImplVulkan_Shutdown();
		ImGui::DestroyContext();
	}

	void ImGuiLayer::NewFrame(fp64 deltaTime)
	{
		ImGui_ImplVulkan_NewFrame();
		ImGui_ImplSDL3_NewFrame();
		ImGui::NewFrame();

		ImGui::DockSpaceOverViewport(
			ImGui::GetID(kViewportDockspaceName), ImGui::GetMainViewport(), ImGuiDockNodeFlags_PassthruCentralNode
		);
	}

	void ImGuiLayer::Render(GPUDevice* gpu, RenderGraph* renderGraph, FRGResourceHandle presentImage)
	{
		// I don't know if setting here read-only as initial layout is a good idea.
		for (ImGuiTexture& imGuiTexture : mTextures)
		{
			imGuiTexture.mRGTexture = renderGraph->RegisterExternalTexture(imGuiTexture.mTexture, ETextureLayout::ReadOnly);
		}

		static FName ImGUIPassName("RenderImGUI");
		FRGPassInitializer pass = renderGraph->AddPass(ImGUIPassName, EPassType::Graphics);
		pass->AddAttachment(presentImage, 0);
		pass->ReadTexture(presentImage);

		for (ImGuiTexture& imGuiTexture : mTextures)
		{
			pass->ReadTexture(imGuiTexture.mRGTexture);
		}

		pass->mExecutePass.BindLambda([](GPUDevice* gpu, CommandBuffer* cmd, FRenderResources& resources)
		{
			ImGui::Render();
			ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd->mVkCommandBuffer);
		});

		gpu->AddOnDestroyCallback(OnDestroyEvent::Delegate::CreateLambda(
			[texturesToDestroy = std::move(mTextures)]() mutable
			{
				for (ImGuiTexture& imGuiTexture : texturesToDestroy)
				{
					ImGui_ImplVulkan_RemoveTexture(imGuiTexture.mDescriptorSet);
				}
			}
		));
	}
} // namespace Turbo

void ImGui::Texture(Turbo::GPUDevice* gpu, Turbo::ImGuiLayer* imGuiLayer, Turbo::THandle<Turbo::Texture> textureHandle)
{
	Turbo::ImGuiTexture& imGuiTexture = imGuiLayer->FindOrRegisterTexture(textureHandle);
	const Turbo::Texture* texture = gpu->AccessTexture(textureHandle);

	const Turbo::THandle<Turbo::Sampler> samplerHandle = Turbo::EngineResources::GetDefaultNearestNeighbourSampler();
	const Turbo::Sampler* sampler = gpu->AccessSampler(samplerHandle);

	imGuiTexture.mDescriptorSet
		= ImGui_ImplVulkan_AddTexture(sampler->mVkSampler, texture->mVkImageView, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
	Image(static_cast<VkDescriptorSet>(imGuiTexture.mDescriptorSet), texture->GetSize2D());
}
