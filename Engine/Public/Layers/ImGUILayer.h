#pragma once

#include "Graphics/GPUDevice.h"
union SDL_Event;

namespace Turbo
{
   struct Texture;
   struct FRGResourceHandle;
   struct ImGuiLayer;
   struct RenderGraph;
}

namespace ImGui
{
	using TextureId = u32;
	void Texture(Turbo::GPUDevice* gpu, Turbo::ImGuiLayer* imguiLayer, Turbo::THandle<Turbo::Texture> textureHandle);
}

namespace Turbo
{
   struct Engine;
   struct Window;
   struct RenderGraph;

   struct ImGuiTexture
	{
		THandle<Texture> mTexture;
		FRGResourceHandle mRGTexture = {};
		VkDescriptorSet mDescriptorSet = {};
	};

	struct ImGuiLayer
	{
	   // TODO(SS): Replace with static sized stack
   	std::vector<ImGuiTexture> mTextures;

      /* Public api */
		ImGuiTexture& FindOrRegisterTexture(THandle<Texture> textureHandle);

		/** Service Api */
		void Init(Engine* engine);
		void Shutdown(Engine* engine);

		void BeginTick(fp64 deltaTime);
		void EndTick(fp64 deltaTime);

		void BeginPresentingFrame(GPUDevice* gpu, RenderGraph* renderGraph, FRGResourceHandle presentImage);

		/* Internals */
		void OnSDLEvent(Window* window, SDL_Event* sdlEvent);
		void SetupTheme();
	};

} // Turbo
