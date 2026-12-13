cmake_minimum_required(VERSION 3.20)

project(sage-lab
    VERSION 0.0.1
    DESCRIPTION "SAGE-Lab / Mochibu — standalone game editor and designer"
    LANGUAGES C CXX
)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SAGELAB_USE_SYSTEM_SDL3 "Use a preinstalled system SDL3 package instead of third_party/SDL" OFF)
option(SAGELAB_ENABLE_VULKAN "Enable Dear ImGui Vulkan backend when Vulkan headers are available" ON)
option(SAGELAB_TEST_EDITOR_GUI "Run desktop editor live-reload integration test" OFF)
option(SAGELAB_BUILD_TESTS "Build SAGE-Lab validation tests" ON)

# SAGE is NEVER embedded or statically linked into SAGE-Lab.
# Engine SDK .zip packs (e.g. sage-sdk-0.14.0-arm64-apple-darwin.zip) and
# host/cross-toolchains (e.g. NIMBUS/KUMO) are ingested, inspected, and loaded
# dynamically at runtime through SAGE-Lab's Settings/Preferences UI.
set(SAGELAB_TEST_SAGE_SDK_ZIP "" CACHE FILEPATH
    "Optional packaged sage-sdk-*.zip used ONLY for runtime ingestion tests (never linked into sage-lab)")

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Vendored permissive third-party dependencies (SDL3, Dear ImGui docking)
add_subdirectory(third_party)
if(SAGELAB_USE_SYSTEM_SDL3)
    find_package(SDL3 CONFIG REQUIRED)
endif()
if(SAGELAB_IMGUI_HAS_VULKAN)
    find_package(Vulkan REQUIRED)
endif()

find_package(LibArchive REQUIRED)
find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)
find_package(json-c CONFIG REQUIRED)
find_package(Threads REQUIRED)

add_library(sagelab_core STATIC
    src/core/json.cpp
    src/input/game_input.cpp
    src/project/project.cpp
    src/project/journal.cpp
    src/project/play_controller.cpp
    src/project/scene_document.cpp
    src/project/schema_document.cpp
    src/asset_browser/thumbnail.cpp
    src/engine/registry.cpp
    src/engine/scene.cpp
    src/engine/schema.cpp
    src/viewport/gizmo.cpp
)
target_include_directories(sagelab_core PUBLIC src)
target_include_directories(sagelab_core PRIVATE third_party/stb)
target_compile_features(sagelab_core PUBLIC cxx_std_17)
target_link_libraries(sagelab_core PUBLIC json-c::json-c OpenSSL::Crypto LibArchive::LibArchive)

add_library(sagelab_sage_backend STATIC
    src/backends/sage/sage_backend.cpp
    src/backends/sage/sage_play.cpp
    src/backends/sage/sage_render.cpp
    src/backends/sage/gpu_scene.cpp
    src/backends/sage/sage_scene.cpp
    src/backends/sage/sage_schema.cpp
    src/backends/sage/schema_ini.cpp
    src/backends/sage/sdk_header.cpp
    src/build/build.cpp
)
target_link_libraries(sagelab_sage_backend PUBLIC sagelab_core SDL3::SDL3)

add_executable(sage-lab
    src/app/main.cpp
    src/app/game_input.cpp
    src/app/app.cpp
    src/ui/nodo.cpp
    src/viewport/scene_view.cpp
    src/viewport/play_bar.cpp
    src/viewport/scene_panels.cpp
    src/inspector/property_grid.cpp
)
if(APPLE)
    set_target_properties(sage-lab PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_GUI_IDENTIFIER "club.mochibu.sagelab"
        MACOSX_BUNDLE_BUNDLE_NAME "Mochi Club"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}")
endif()
file(GLOB_RECURSE SAGELAB_NODO_ASSETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/nodo/*")
if(APPLE)
    foreach(asset IN LISTS SAGELAB_NODO_ASSETS)
        file(RELATIVE_PATH relative "${CMAKE_CURRENT_SOURCE_DIR}/resources/nodo" "${asset}")
        get_filename_component(directory "${relative}" DIRECTORY)
        set_source_files_properties("${asset}" PROPERTIES MACOSX_PACKAGE_LOCATION "Resources/nodo/${directory}")
    endforeach()
    target_sources(sage-lab PRIVATE ${SAGELAB_NODO_ASSETS})
else()
    add_custom_command(TARGET sage-lab POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/nodo" "$<TARGET_FILE_DIR:sage-lab>/resources/nodo")
    install(DIRECTORY resources/nodo DESTINATION share/sage-lab)
endif()
target_link_libraries(sage-lab PRIVATE sagelab_sage_backend sagelab::imgui Threads::Threads)
if(SAGELAB_IMGUI_HAS_VULKAN)
    # Make the installed desktop Vulkan loader discoverable to SDL even when
    # launched from Finder without Homebrew paths in the process environment.
    target_link_libraries(sage-lab PRIVATE Vulkan::Vulkan)
endif()
foreach(target sagelab_core sagelab_sage_backend sage-lab)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

if(SAGELAB_TEST_SAGE_SDK_ZIP)
    if(EXISTS "${SAGELAB_TEST_SAGE_SDK_ZIP}")
        message(STATUS "Test SAGE SDK zip configured for runtime ingestion tests: ${SAGELAB_TEST_SAGE_SDK_ZIP}")
    else()
        message(FATAL_ERROR "SAGELAB_TEST_SAGE_SDK_ZIP='${SAGELAB_TEST_SAGE_SDK_ZIP}' does not exist.")
    endif()
endif()

if(SAGELAB_BUILD_TESTS)
    include(CTest)
    add_subdirectory(tests)
endif()

install(TARGETS sage-lab BUNDLE DESTINATION . RUNTIME DESTINATION bin)

message(STATUS
    "Configured ${PROJECT_NAME} ${PROJECT_VERSION} "
    "(standalone zero-embed editor, system_sdl3=${SAGELAB_USE_SYSTEM_SDL3}, vulkan=${SAGELAB_ENABLE_VULKAN})")

# Original editor shaders, compiled independently of any engine SDK checkout.
find_program(SAGELAB_GLSLC glslc)
if(SAGELAB_GLSLC)
    foreach(stage vert frag)
        set(shader "${CMAKE_CURRENT_BINARY_DIR}/shaders/scene.${stage}.spv")
        add_custom_command(OUTPUT "${shader}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
            COMMAND "${SAGELAB_GLSLC}" --target-env=vulkan1.2 "${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders/scene.${stage}" -o "${shader}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/shaders/scene.${stage}" VERBATIM)
        list(APPEND SAGELAB_SCENE_SHADERS "${shader}")
    endforeach()
    add_custom_target(sagelab_shaders ALL DEPENDS ${SAGELAB_SCENE_SHADERS})
    add_dependencies(sage-lab sagelab_shaders)
    add_dependencies(sagelab_sage_backend sagelab_shaders)
    target_compile_definitions(sagelab_sage_backend PUBLIC SAGELAB_HAS_SCENE_SHADERS=1)
    if(APPLE)
        set_source_files_properties(${SAGELAB_SCENE_SHADERS} PROPERTIES GENERATED TRUE MACOSX_PACKAGE_LOCATION "Resources/shaders")
        target_sources(sage-lab PRIVATE ${SAGELAB_SCENE_SHADERS})
    else()
        add_custom_command(TARGET sage-lab POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders" "$<TARGET_FILE_DIR:sage-lab>/shaders")
        install(FILES ${SAGELAB_SCENE_SHADERS} DESTINATION share/sage-lab/shaders)
    endif()
else()
    message(STATUS "glslc not found: the shaded scene viewport will be unavailable; wireframe editing and Ink material previews remain available")
endif()
