# All dependencies come through FetchContent and are linked statically. The first build takes a few minutes.
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# --- SDL3 -------------------------------------------------------------------
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)

# --- Dear ImGui (has no CMake of its own, we build it ourselves, see below) --
if(EMSCRIPTEN)
    # The WebGPU backend comes with SDL 3.6. Until that is released: main of 2026-12-30, plus fixes for the backend. ImGui has
    # no shaders for WebGPU yet. Both patches come from the lotro-viewer. Native builds stay with the release.
    file(MD5 "${CMAKE_SOURCE_DIR}/cmake/patches/sdl-webgpu.patch" _sdl_patch) # a changed patch has to be applied again
    file(MD5 "${CMAKE_SOURCE_DIR}/cmake/patches/imgui-wgsl.patch" _imgui_patch)
    set(SDL_PTHREADS ON CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL3
        URL           https://github.com/libsdl-org/SDL/archive/46dc9eae28616e735615618964cedd261129f00c.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        PATCH_COMMAND "${CMAKE_COMMAND}" -DPATCH=${CMAKE_SOURCE_DIR}/cmake/patches/sdl-webgpu.patch -DHASH=${_sdl_patch} -P "${CMAKE_SOURCE_DIR}/cmake/Patch.cmake")
    FetchContent_Declare(imgui
        URL           https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        PATCH_COMMAND "${CMAKE_COMMAND}" -DPATCH=${CMAKE_SOURCE_DIR}/cmake/patches/imgui-wgsl.patch -DHASH=${_imgui_patch} -P "${CMAKE_SOURCE_DIR}/cmake/Patch.cmake")
else()
    FetchContent_Declare(SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG        release-3.4.22
        GIT_SHALLOW    TRUE)
    FetchContent_Declare(imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG        v1.93.1
        GIT_SHALLOW    TRUE)
endif()

# --- plutovg + plutosvg (SVG rasterizer, pure C) ----------------------------
set(PLUTOVG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(PLUTOSVG_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(PLUTOSVG_ENABLE_FREETYPE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(plutovg
    GIT_REPOSITORY https://github.com/sammycage/plutovg.git
    GIT_TAG        v1.3.3
    GIT_SHALLOW    TRUE)
FetchContent_Declare(plutosvg
    GIT_REPOSITORY https://github.com/sammycage/plutosvg.git
    GIT_TAG        v0.0.8
    GIT_SHALLOW    TRUE)

# --- nlohmann/json ----------------------------------------------------------
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.12.0
    GIT_SHALLOW    TRUE)

# --- doctest ----------------------------------------------------------------
set(DOCTEST_WITH_TESTS OFF CACHE BOOL "" FORCE)
set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
FetchContent_Declare(doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG        v2.5.3
    GIT_SHALLOW    TRUE)

# --- stb (header-only) ------------------------------------------------------
# stb has no releases. Pinned to a commit (master of 2026-12-22): `master` itself would silently give every fresh clone
# a different state of stb_vorbis/stb_truetype. Tarball instead of Git: a commit hash does not work with GIT_SHALLOW, and
# a full clone would fetch the whole history; the checksum guards the content.
FetchContent_Declare(stb
    URL      https://github.com/nothings/stb/archive/21866938dc8288aec83f31bb02e655a0d3847cd7.tar.gz
    URL_HASH SHA256=53acae7521c3456309e5ca44a738819040e2c458b1a8e808d2950abbea5e146c
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

FetchContent_MakeAvailable(SDL3 plutovg plutosvg nlohmann_json imgui stb)
if(NEULAND_BUILD_TESTS)
    FetchContent_MakeAvailable(doctest)
endif()

# ImGui target with the SDL3 + SDLGPU3 backends
add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlgpu3.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC SDL3::SDL3-static)

add_library(stb INTERFACE)
target_include_directories(stb INTERFACE ${stb_SOURCE_DIR})

# Keep warnings of the dependencies out of our build (MSVC: SDL sets /W3 itself, do not override it)
foreach(_t SDL3-static imgui plutovg plutosvg)
    if(TARGET ${_t})
        set_target_properties(${_t} PROPERTIES FOLDER "deps")
        if(NOT MSVC)
            target_compile_options(${_t} PRIVATE -w)
        endif()
    endif()
endforeach()
