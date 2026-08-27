cmake_minimum_required(VERSION 3.24)
project(anno-poc VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(BUILD_SHARED_LIBS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(ANNO_BUILD_TESTS "Build headless sim tests" ON)

if(MSVC)
    add_compile_options(/W4 /permissive- /Zc:__cplusplus /utf-8 /MP)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wno-missing-field-initializers)
endif()

include(cmake/Deps.cmake)

# ---------------------------------------------------------------------------
# anno_core: core + sim + data. Keine SDL-/Gfx-Abhaengigkeit, headless testbar.
# ---------------------------------------------------------------------------
add_library(anno_core STATIC
    src/core/log.cpp
    src/sim/world.cpp
)
target_include_directories(anno_core PUBLIC src)
target_link_libraries(anno_core PUBLIC nlohmann_json::nlohmann_json)
target_compile_definitions(anno_core PUBLIC ANNO_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# ---------------------------------------------------------------------------
# anno: das Spiel
# ---------------------------------------------------------------------------
add_executable(anno
    src/main.cpp
    src/platform/app.cpp
    src/gfx/gpu_device.cpp
    src/game/game.cpp
    src/ui/debug_panels.cpp
)
target_link_libraries(anno PRIVATE anno_core SDL3::SDL3-static imgui plutosvg::plutosvg stb)
set_target_properties(anno PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ANNO_BUILD_TESTS)
    enable_testing()
    add_executable(sim_tests tests/sim_tests.cpp)
    target_link_libraries(sim_tests PRIVATE anno_core doctest::doctest)
    add_test(NAME sim_tests COMMAND sim_tests)
endif()
