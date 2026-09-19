include(CPM)

add_subdirectory(STB)

# Vulkan related libs
CPMAddPackage(GITHUB_REPOSITORY "KhronosGroup/Vulkan-Headers" GIT_TAG "v1.4.350")
CPMAddPackage(GITHUB_REPOSITORY "GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator" GIT_TAG "v3.4.0")

CPMAddPackage(GITHUB_REPOSITORY "charles-lunarg/vk-bootstrap" GIT_TAG "v1.4.350")
CPMAddPackage(GITHUB_REPOSITORY "zeux/volk" GIT_TAG "1.4.350")

CPMAddPackage(GITHUB_REPOSITORY "gabime/spdlog" GIT_TAG "v1.15.3")
CPMAddPackage(GITHUB_REPOSITORY "g-truc/glm" GIT_TAG "8f6213d" OPTIONS "GLM_ENABLE_SIMD_AVX2 ON")
CPMAddPackage(GITHUB_REPOSITORY "wolfpld/tracy" GIT_TAG "v0.12.2" OPTIONS "TRACY_ON_DEMAND ON")
CPMAddPackage(GITHUB_REPOSITORY "spnda/fastgltf" GIT_TAG "v0.9.0")

# Libs i want to remove
CPMAddPackage(GITHUB_REPOSITORY "fmtlib/fmt" GIT_TAG "12.2.0")
CPMAddPackage(GITHUB_REPOSITORY "Neargye/magic_enum" GIT_TAG "v0.9.8")
CPMAddPackage(GITHUB_REPOSITORY "spnda/dds_image" GIT_TAG "6af8726")
CPMAddPackage(GITHUB_REPOSITORY "skypjack/entt" GIT_TAG "v3.16.0")
#end

CPMAddPackage(
   GITHUB_REPOSITORY "libsdl-org/SDL"
   GIT_TAG "release-3.4.12"
   OPTIONS "SDL_TEST_LIBRARY OFF"
           "SDL_TEST OFF"
           "SDL_STATIC OFF"
)

# ImGui
CPMAddPackage(GITHUB_REPOSITORY "ocornut/imgui" GIT_TAG "v1.92.8-docking" DOWNLOAD_ONLY YES)
add_library(turbo_imgui STATIC
   ${imgui_SOURCE_DIR}/imgui.cpp
   ${imgui_SOURCE_DIR}/imgui_draw.cpp
   ${imgui_SOURCE_DIR}/imgui_tables.cpp
   ${imgui_SOURCE_DIR}/imgui_widgets.cpp

   ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
   ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp

   ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
   ${imgui_SOURCE_DIR}/misc/cpp/imgui_stdlib.cpp
)
target_link_libraries(turbo_imgui PRIVATE Vulkan::Headers)
target_link_libraries(turbo_imgui PRIVATE SDL3::SDL3)

target_compile_definitions(turbo_imgui PUBLIC -DIMGUI_IMPL_VULKAN_NO_PROTOTYPES)
target_compile_definitions(turbo_imgui PUBLIC -DIMGUI_USE_WCHAR32)
target_link_libraries(turbo_imgui PRIVATE glm::glm)

target_include_directories(turbo_imgui PUBLIC ${imgui_SOURCE_DIR})
target_include_directories(turbo_imgui PUBLIC ImGui)
target_compile_definitions(turbo_imgui PUBLIC -DIMGUI_USER_CONFIG="ImGuiConfig.h")

# ImGuizmo
CPMAddPackage(GITHUB_REPOSITORY "CedricGuillemet/ImGuizmo" GIT_TAG "be8aa4a" DOWNLOAD_ONLY YES)
add_library(turbo_imguizmo STATIC
   ${ImGuizmo_SOURCE_DIR}/src/ImGuizmo.cpp
   ${ImGuizmo_SOURCE_DIR}/src/GraphEditor.cpp
   ${ImGuizmo_SOURCE_DIR}/src/ImCurveEdit.cpp
   ${ImGuizmo_SOURCE_DIR}/src/ImGradient.cpp
   ${ImGuizmo_SOURCE_DIR}/src/ImSequencer.cpp
   ${ImGuizmo_SOURCE_DIR}/src/ImVectorEditor.cpp
)
target_link_libraries(turbo_imguizmo PRIVATE turbo_imgui)
target_link_libraries(turbo_imguizmo PRIVATE glm::glm)
target_include_directories(turbo_imguizmo PUBLIC ${ImGuizmo_SOURCE_DIR}/src)

include(Slang.cmake)

add_subdirectory(RenderDoc)
