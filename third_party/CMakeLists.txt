# Third-party permissive dependencies (Git submodules)

# -----------------------------------------------------------------------------
# SDL3 (zlib)
# -----------------------------------------------------------------------------
if(SAGELAB_USE_SYSTEM_SDL3)
    find_package(SDL3 CONFIG REQUIRED)
else()
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/SDL/CMakeLists.txt")
        message(FATAL_ERROR
            "third_party/SDL submodule is missing. "
            "Run: git submodule update --init --recursive "
            "(or pass -DSAGELAB_USE_SYSTEM_SDL3=ON).")
    endif()

    set(SDL_SHARED OFF CACHE BOOL "Build SDL3 shared library" FORCE)
    set(SDL_STATIC ON CACHE BOOL "Build SDL3 static library" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "Build SDL3 test library" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "Build SDL3 tests" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "Build SDL3 examples" FORCE)

    add_subdirectory(SDL EXCLUDE_FROM_ALL)
endif()

# -----------------------------------------------------------------------------
# Dear ImGui — docking branch (MIT)
# -----------------------------------------------------------------------------
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/imgui")
if(NOT EXISTS "${IMGUI_DIR}/imgui.cpp")
    message(FATAL_ERROR
        "third_party/imgui submodule is missing. "
        "Run: git submodule update --init --recursive")
endif()

set(SAGELAB_IMGUI_SOURCES
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_demo.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_sdl3.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_sdlrenderer3.cpp"
)

set(SAGELAB_IMGUI_HAS_VULKAN FALSE)
if(SAGELAB_ENABLE_VULKAN)
    find_package(Vulkan QUIET)
    if(Vulkan_FOUND)
        list(APPEND SAGELAB_IMGUI_SOURCES
            "${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp"
        )
        set(SAGELAB_IMGUI_HAS_VULKAN TRUE)
    else()
        message(STATUS "Vulkan not found; sagelab_imgui configured without imgui_impl_vulkan.")
    endif()
endif()

add_library(sagelab_imgui STATIC ${SAGELAB_IMGUI_SOURCES})
add_library(sagelab::imgui ALIAS sagelab_imgui)

target_include_directories(sagelab_imgui PUBLIC
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
)
target_compile_features(sagelab_imgui PUBLIC cxx_std_17)
set_target_properties(sagelab_imgui PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(sagelab_imgui PUBLIC SDL3::SDL3)

if(SAGELAB_IMGUI_HAS_VULKAN)
    target_link_libraries(sagelab_imgui PUBLIC Vulkan::Headers)
    target_compile_definitions(sagelab_imgui PUBLIC SAGELAB_IMGUI_HAS_VULKAN=1 IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
endif()
set(SAGELAB_IMGUI_HAS_VULKAN ${SAGELAB_IMGUI_HAS_VULKAN} PARENT_SCOPE)
