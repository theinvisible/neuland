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
    # Statische CRT: die Exe soll ohne installiertes VC++-Redistributable laufen
    # (Weitergabe an Tester, siehe cmake/Dist.cmake). Muss vor include(cmake/Deps.cmake)
    # stehen — sonst bekommen die FetchContent-Targets (SDL3, ImGui, plutovg/plutosvg)
    # noch die dynamische Runtime, und der Linker quittiert das mit LNK2038.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /MP)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# Strenge Warnungen nur fuer unsere eigenen Targets, nicht fuer die Dependencies.
function(anno_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /Zc:__cplusplus)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-missing-field-initializers)
    endif()
endfunction()

# Threads: nur fuer die Orchestrierung oberhalb der Sim (game/sim_runner.cpp) und die Tests dazu.
# **Nicht** fuer anno_core — dort sind Threading-Primitive verboten (THREADING.md R1).
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

include(cmake/Deps.cmake)

# ---------------------------------------------------------------------------
# anno_core: core + sim + data. Keine SDL-/Gfx-Abhaengigkeit, headless testbar.
# ---------------------------------------------------------------------------
add_library(anno_core STATIC
    src/core/log.cpp
    src/data/audio_defs.cpp
    src/sim/world.cpp
    src/sim/mapgen.cpp
    src/sim/buildings.cpp
    src/sim/commands.cpp
    src/sim/production.cpp
    src/sim/roads.cpp
    src/sim/logistics.cpp
    src/sim/population.cpp
    src/sim/economy.cpp
    src/sim/pathfind.cpp
    src/sim/ship.cpp
    src/sim/scenario.cpp
    src/sim/route.cpp
    src/sim/layout.cpp
    src/sim/ai.cpp
    src/sim/match.cpp
    src/sim/trade.cpp
    src/sim/snapshot.cpp
    src/data/defs.cpp
    src/data/save.cpp
)
target_include_directories(anno_core PUBLIC src)
target_link_libraries(anno_core PUBLIC nlohmann_json::nlohmann_json)
target_compile_definitions(anno_core PUBLIC ANNO_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
anno_set_warnings(anno_core)

# ---------------------------------------------------------------------------
# anno: das Spiel
# ---------------------------------------------------------------------------
include(cmake/Shaders.cmake)

add_executable(anno
    src/main.cpp
    src/platform/app.cpp
    src/platform/paths.cpp
    src/gfx/gpu_device.cpp
    src/gfx/shader.cpp
    src/gfx/svg_raster.cpp
    src/gfx/raster_worker.cpp
    src/gfx/atlas.cpp
    src/gfx/sprite_library.cpp
    src/gfx/sprite_batch.cpp
    src/gfx/stb_impl.cpp
    src/gfx/font.cpp
    src/audio/vorbis_impl.c
    src/audio/sound.cpp
    src/audio/device.cpp
    src/audio/soundscape.cpp
    src/audio/audio.cpp
    src/platform/keymap.cpp
    src/platform/settings.cpp
    src/game/game.cpp
    src/game/sim_host.cpp
    src/game/sim_runner.cpp
    src/game/build_mode.cpp
    src/game/carts.cpp
    src/game/ships.cpp
    src/game/game_hud.cpp
    src/game/game_menu.cpp
    src/game/minimap.cpp
    src/ui/debug_panel.cpp
    src/ui/hud.cpp
    src/ui/info_model.cpp
    src/ui/minimap_image.cpp
)
target_link_libraries(anno PRIVATE anno_core SDL3::SDL3-static imgui plutosvg::plutosvg stb Threads::Threads)
set_target_properties(anno PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
anno_set_warnings(anno)
# stb_vorbis ist Fremdcode und soll keine Warnungen in unseren Build tragen. Das pragma
# in vorbis_impl.c allein reicht bei MSVC nicht: C4701 entsteht erst bei der Codeerzeugung.
if(MSVC)
    set_source_files_properties(src/audio/vorbis_impl.c PROPERTIES COMPILE_OPTIONS "/W0")
else()
    set_source_files_properties(src/audio/vorbis_impl.c PROPERTIES COMPILE_OPTIONS "-w")
endif()
if(TARGET shaders)
    add_dependencies(anno shaders)
endif()

# ---------------------------------------------------------------------------
# dist: Weitergabe-Paket (Exe + assets + shaders) als ZIP, nicht Teil von ALL
# ---------------------------------------------------------------------------
include(cmake/Dist.cmake)

# ---------------------------------------------------------------------------
# sim_headless: Balancing-CLI ohne SDL (Szenario laden, N Ticks, Lagertabelle / CSV)
# ---------------------------------------------------------------------------
option(ANNO_BUILD_TOOLS "Build headless tools (sim_headless)" ON)
if(ANNO_BUILD_TOOLS)
    add_executable(sim_headless src/tools/sim_headless.cpp)
    target_link_libraries(sim_headless PRIVATE anno_core)
    set_target_properties(sim_headless PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    anno_set_warnings(sim_headless)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(ANNO_BUILD_TESTS)
    enable_testing()
    # sim_host/sim_runner sind SDL-frei und werden deshalb direkt mitkompiliert — sonst waere der
    # Sim-Thread per Konstruktion untestbar (THREADING.md §9), und R10 verlangt Determinismustests
    # mit variierender Nebenlaeufigkeit. Muster wie bei ui/info_model.cpp und audio/soundscape.cpp.
    # platform/keymap.cpp ist SDL-*funktions*frei (nur SDL_keycode.h, ein Enum-Header) und kommt darum wie
    # sim_host/sim_runner direkt mit: die Tabelle Aktion->Taste soll headless pruefbar sein (M22).
    # gfx/raster_worker.cpp ist SDL-frei (nur ISvgRasterizer + Bitmap): der Rasterizer-Thread (M23.2) wird mit einem
    # Fake-Rasterizer geprueft — Reihenfolge, A/B-Gleichheit zum Inline-Modus, Disk-Cache, Stop mit offenen Jobs.
    add_executable(sim_tests tests/sim_tests.cpp src/ui/info_model.cpp src/ui/minimap_image.cpp src/audio/soundscape.cpp
                             src/game/sim_host.cpp src/game/sim_runner.cpp src/platform/keymap.cpp src/gfx/raster_worker.cpp)
    target_link_libraries(sim_tests PRIVATE anno_core doctest::doctest Threads::Threads)
    target_include_directories(sim_tests PRIVATE $<TARGET_PROPERTY:SDL3::SDL3-static,INTERFACE_INCLUDE_DIRECTORIES>)
    anno_set_warnings(sim_tests)
    if(MSVC)
        target_compile_options(sim_tests PRIVATE /bigobj) # >65k Sektionen seit den Rodungs-Tests (C1128 im Release)
    endif()
    add_test(NAME sim_tests COMMAND sim_tests)
endif()
