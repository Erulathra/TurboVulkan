#include "Graphics/ShaderCompiler.h"

#include <filesystem>
#include <slang-com-ptr.h>
#include <slang.h>

#include "Graphics/ResourceBuilders.h"
#include "Graphics/VulkanHelpers.h"
#include "ProfilingMacros.h"

namespace Turbo
{
	void ShaderCompiler::Init(Engine* engine)
	{
      TRACE_ZONE_SCOPED_N("Slang: Create global session");
		TURBO_LOG(LogSlang, Info, "Initializing Slang shader compiler.");

		// TODO(SS): Replace with ZII
		new (this) ShaderCompiler;

		slang::createGlobalSession(mGlobalSession.writeRef());

		CreateSession();
	}

	void ShaderCompiler::Shutdown(Engine* engine)
	{
		TURBO_LOG(LogSlang, Info, "Destroying Slang shader compiler.");

		mSession = nullptr;
		mGlobalSession = nullptr;
		slang::shutdown();
	}

	void ShaderCompiler::ClearRuntimeCache()
	{
		mSession = nullptr;
		CreateSession();
	}

	VkShaderModule ShaderCompiler::CompileShader(VkDevice device, const ShaderStage& shaderStage)
	{
		TRACE_ZONE_SCOPED_FORMAT(CompileShader, "Compile Shader {}", shaderStage.mShaderName)
		TURBO_LOG(LogSlang, Info, "Compiling `{}` ({}) shader.", shaderStage.mShaderName, GetShaderStageName(shaderStage.mStage));

		VkShaderModule result = nullptr;

		Slang::ComPtr<slang::IBlob> diagnosticsBlob;
		Slang::ComPtr<slang::IModule> module;

		{
			TRACE_ZONE_SCOPED_N("Load Module")

			module = mSession->loadModule(shaderStage.mShaderName.ToCString(), diagnosticsBlob.writeRef());
			PrintMessageIfNeeded(diagnosticsBlob);

			if (!module)
			{
				TURBO_LOG(LogSlang, Error, "Error during shader module creation.");
				return result;
			}

			const std::string loadedShaderPath = module->getFilePath();
			TURBO_LOG(LogSlang, Info, "Shader `{}` loaded from `{}`.", shaderStage.mShaderName, loadedShaderPath);
		}

		Slang::ComPtr<slang::IComponentType> composedProgram;
		{
			TRACE_ZONE_SCOPED_N("Compose and compile program")

			Slang::ComPtr<slang::IEntryPoint> entryPoint;
			module->findEntryPointByName(GetShaderEntryPointName(shaderStage.mStage), entryPoint.writeRef());
			if (!entryPoint)
			{
				TURBO_LOG(LogSlang, Error, "Invalid or missing entry point.");
				return result;
			}

			std::vector<slang::IComponentType*> componentTypes = {module, entryPoint};

			const SlangResult compilationResult = mSession->createCompositeComponentType(
				componentTypes.data(),
				static_cast<SlangInt>(componentTypes.size()),
				composedProgram.writeRef(),
				diagnosticsBlob.writeRef()
			);

			PrintMessageIfNeeded(diagnosticsBlob);
			if (compilationResult != SLANG_OK)
			{
				TURBO_LOG(LogSlang, Error, "Error {} during shader program compilation.", compilationResult);
				return result;
			}
		}

		Slang::ComPtr<slang::IComponentType> linkedProgram;
		{
			TRACE_ZONE_SCOPED_N("Link composed program")
			TURBO_LOG(LogSlang, Info, "Linking {} shader.", shaderStage.mShaderName);
			const SlangResult linkingResult = composedProgram->link(linkedProgram.writeRef(), diagnosticsBlob.writeRef());

			PrintMessageIfNeeded(diagnosticsBlob);
			if (linkingResult != SLANG_OK)
			{
				TURBO_LOG(LogSlang, Error, "Error {} during shader program linking.", linkingResult);
				return result;
			}
		}

		{
			TRACE_ZONE_SCOPED_N("Compile SPIRV shader to driver format")

			Slang::ComPtr<slang::IBlob> spirvCode;
			SlangResult finalResult = linkedProgram->getEntryPointCode(0, 0, spirvCode.writeRef(), diagnosticsBlob.writeRef());

			PrintMessageIfNeeded(diagnosticsBlob);
			if (finalResult != SLANG_OK)
			{
				TURBO_LOG(LogSlang, Error, "Unknown shader compilation error ({})", finalResult);
				return result;
			}

			VkShaderModuleCreateInfo createInfo = {};
			createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
			createInfo.pNext = nullptr;

			createInfo.pCode = static_cast<const u32*>(spirvCode->getBufferPointer());
			createInfo.codeSize = spirvCode->getBufferSize();

			CHECK_VULKAN(vkCreateShaderModule(device, &createInfo, nullptr, &result));
		}

		return result;
	}

	void ShaderCompiler::CreateSession()
	{
   	TRACE_ZONE_SCOPED_N("Slang: Create session");

		slang::TargetDesc targetDesc = {};
		targetDesc.format = SLANG_SPIRV;
		targetDesc.forceGLSLScalarBufferLayout = true;

		slang::SessionDesc sessionDesc = {};

		const std::string shaderPathString = kShaderPath.string();

		const std::array<const char*, 1> kShaderSearchPaths = {
         shaderPathString.c_str()
		};

		sessionDesc.searchPaths = kShaderSearchPaths.data();
		sessionDesc.searchPathCount = kShaderSearchPaths.size();

		sessionDesc.targets = &targetDesc;
		sessionDesc.targetCount = 1;

		std::vector<slang::CompilerOptionEntry> compilerOptions  = {
   		{ slang::CompilerOptionName::UseUpToDateBinaryModule, {slang::CompilerOptionValueKind::Int, 1, 0, nullptr, nullptr} },

#if SHADER_DEBUG_SYMBOLS
			{slang::CompilerOptionName::Optimization, {slang::CompilerOptionValueKind::Int, SLANG_OPTIMIZATION_LEVEL_NONE, 0, nullptr, nullptr}},
			{slang::CompilerOptionName::EmitSpirvDirectly, {slang::CompilerOptionValueKind::Int, 1, 0, nullptr, nullptr}},
			{slang::CompilerOptionName::DebugInformation, {slang::CompilerOptionValueKind::Int, SLANG_DEBUG_INFO_LEVEL_STANDARD, 0, nullptr, nullptr}},
#else // SHADER_DEBUG_SYMBOLS
			{ slang::CompilerOptionName::Optimization, {slang::CompilerOptionValueKind::Int, SLANG_OPTIMIZATION_LEVEL_MAXIMAL, 0, nullptr, nullptr} },
#endif // else SHADER_DEBUG_SYMBOLS
		};

		sessionDesc.compilerOptionEntries = compilerOptions.data();
		sessionDesc.compilerOptionEntryCount = compilerOptions.size();

		mGlobalSession->createSession(sessionDesc, mSession.writeRef());
	}

	void ShaderCompiler::PrintMessageIfNeeded(slang::IBlob* diagnosticsBlob)
	{
		if (diagnosticsBlob)
		{
			TURBO_LOG(LogSlang, Info, "Message: \n{}", static_cast<LiteralString>(diagnosticsBlob->getBufferPointer()));
		}
	}

} // Turbo
