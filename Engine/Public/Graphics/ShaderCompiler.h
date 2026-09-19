#pragma once

#include <filesystem>
#include <string_view>
#include "Graphics/ShaderCompiler.h"

#include "slang.h"
#include "slang-com-ptr.h"

DECLARE_LOG_CATEGORY(LogSlang, Display, Display)

#ifndef SHADER_DEBUG_SYMBOLS
#define SHADER_DEBUG_SYMBOLS !TURBO_BUILD_SHIPPING
#endif // defined SHADER_DEBUG_SYMBOLS

namespace Turbo
{
   struct Engine;
	struct ShaderStage;

	// TODO(SS): Replace with GLSL compiler

	struct ShaderCompiler
	{
	   /* Constatns */
		inline static const std::filesystem::path kShaderPath = "Shaders"s;
		inline static const std::string kShaderModuleExtension = ".slang-module"s;
		inline static const std::string kShaderExtension = ".slang"s;

      /* Data */
		Slang::ComPtr<slang::IGlobalSession> mGlobalSession;
		Slang::ComPtr<slang::ISession> mSession;

		/* Api */
		void Init(Engine* engine);
		void Shutdown(Engine* engine);
		void ClearRuntimeCache();

		VkShaderModule CompileShader(VkDevice device, const ShaderStage& shaderStage);

		/* Internals */
		void CreateSession();
		void PrintMessageIfNeeded(slang::IBlob* diagnosticsBlob);
	};
} // Turbo
