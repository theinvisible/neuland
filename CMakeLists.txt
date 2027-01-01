cmake_minimum_required(VERSION 3.24)
project(neuland VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(BUILD_SHARED_LIBS OFF)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

option(NEULAND_BUILD_TESTS "Build headless sim tests" ON)
# Warnungen als Fehler (/WX bzw. -Werror), nur fuer eigene Targets — die CI schaltet es ein, damit sich
# Warnungen nicht still ansammeln. Lokal aus: ein halbfertiger Zwischenstand soll bauen duerfen.
option(NEULAND_WERROR "Treat warnings as errors in own targets" OFF)

if(MSVC)
    # Statische CRT: die Exe soll ohne installiertes VC++-Redistributable laufen
    # (Weitergabe an Tester, siehe cmake/Dist.cmake). Muss vor include(cmake/Deps.cmake)
    # stehen — sonst bekommen die FetchContent-Targets (SDL3, ImGui, plutovg/plutosvg)
    # noch die dynamische Runtime, und der Linker quittiert das mit LNK2038.
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8 /MP)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

if(EMSCRIPTEN)
    # Browser version (devlog 110). Every object in the module needs the same flags, so this comes before the dependencies.
    # Exceptions: savegames and defs rely on them, and Emscripten turns them off by default.
    add_compile_options(-pthread -fwasm-exceptions)
    add_link_options(-pthread -fwasm-exceptions)
endif()

# Strenge Warnungen nur fuer unsere eigenen Targets, nicht fuer die Dependencies.
function(neuland_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /Zc:__cplusplus)
        if(NEULAND_WERROR)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wno-missing-field-initializers)
        if(NEULAND_WERROR)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

# Threads: nur fuer die Orchestrierung oberhalb der Sim (game/sim_runner.cpp) und die Tests dazu.
# **Nicht** fuer neuland_core — dort sind Threading-Primitive verboten (THREADING.md R1).
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

include(cmake/Deps.cmake)

# ---------------------------------------------------------------------------
# neuland_core: core + sim + data. Keine SDL-/Gfx-Abhaengigkeit, headless testbar.
# ---------------------------------------------------------------------------
add_library(neuland_core STATIC
    src/core/log.cpp
    src/core/i18n.cpp
    src/core/text_format.cpp
    src/data/audio_defs.cpp
    src/data/model_defs.cpp
    src/data/mesh_asset.cpp
    src/sim/world.cpp
    src/sim/mapgen.cpp
    src/sim/deposits.cpp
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
    src/data/lang.cpp
    src/data/save.cpp
)
target_include_directories(neuland_core PUBLIC src)
target_link_libraries(neuland_core PUBLIC nlohmann_json::nlohmann_json)
target_compile_definitions(neuland_core PUBLIC NEULAND_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
neuland_set_warnings(neuland_core)
# Determinismus (Regel 2): keine FMA-Kontraktion. Die Kartenerzeugung rechnet in f32 (fbm, smootherstep, sqrt),
# und a*b+c als ein FMA rundet einmal statt zweimal — GCC/Clang tun das auf aarch64 oder mit -march=native von
# selbst, der Golden-Hash (terrainHash) braeche dann je nach Rechner. PUBLIC, weil Sim-Rechnungen auch inline in
# Headern stehen, die Spiel und Tests mitkompilieren. MSVC kontrahiert unter /fp:precise seit VS 2022 nicht mehr
# (erst mit /fp:contract), dort ist nichts zu tun.
if(NOT MSVC)
    target_compile_options(neuland_core PUBLIC -ffp-contract=off)
endif()

# ---------------------------------------------------------------------------
# neuland: das Spiel
# ---------------------------------------------------------------------------
include(cmake/Shaders.cmake)

add_executable(neuland
    src/main.cpp
    src/platform/app.cpp
    src/platform/web.cpp
    src/platform/paths.cpp
    src/gfx/gpu_device.cpp
    src/gfx/shader.cpp
    src/gfx/svg_raster.cpp
    src/gfx/atlas.cpp
    src/gfx/sprite_library.cpp
    src/gfx/sprite_batch.cpp
    src/gfx/mesh_renderer.cpp
    src/gfx/icon_atlas.cpp
    src/gfx/outline_pass.cpp
    src/gfx/model_mesh.cpp
    src/gfx/texture_gen.cpp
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
    src/game/game_render.cpp
    src/game/game_render3d.cpp
    src/game/terrain3d.cpp
    src/game/game_session.cpp
    src/game/sim_host.cpp
    src/game/sim_runner.cpp
    src/game/build_mode.cpp
    src/game/units.cpp
    src/game/workers.cpp
    src/game/game_hud.cpp
    src/game/game_input.cpp
    src/game/game_debug.cpp
    src/game/game_saves.cpp
    src/game/game_settings.cpp
    src/game/game_ship_panel.cpp
    src/game/game_menu.cpp
    src/game/minimap.cpp
    src/ui/debug_panel.cpp
    src/ui/hud.cpp
    src/ui/info_model.cpp
    src/ui/minimap_image.cpp
)
target_link_libraries(neuland PRIVATE neuland_core SDL3::SDL3-static imgui plutosvg::plutosvg stb Threads::Threads)
set_target_properties(neuland PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
neuland_set_warnings(neuland)
if(WIN32)
    # Exe icon. The dependency scan of .rc files only sees #includes, so name the .ico: a new icon has to relink the exe.
    target_sources(neuland PRIVATE packaging/windows/neuland.rc)
    set_source_files_properties(packaging/windows/neuland.rc PROPERTIES
        OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/packaging/windows/neuland.ico")
endif()
# Fuer --version (Rauchtest der Release-Pakete, RELEASE.md). Quelle ist allein project(... VERSION ...) oben.
target_compile_definitions(neuland PRIVATE NEULAND_VERSION="${PROJECT_VERSION}")
# stb_vorbis ist Fremdcode und soll keine Warnungen in unseren Build tragen. Das pragma
# in vorbis_impl.c allein reicht bei MSVC nicht: C4701 entsteht erst bei der Codeerzeugung.
if(MSVC)
    set_source_files_properties(src/audio/vorbis_impl.c PROPERTIES COMPILE_OPTIONS "/W0")
else()
    set_source_files_properties(src/audio/vorbis_impl.c PROPERTIES COMPILE_OPTIONS "-w")
endif()
if(TARGET shaders)
    add_dependencies(neuland shaders)
endif()

# ---------------------------------------------------------------------------
# dist: Weitergabe-Paket (Exe + assets + shaders) als ZIP, nicht Teil von ALL
# ---------------------------------------------------------------------------
if(EMSCRIPTEN)
    include(cmake/Web.cmake)
else()
    include(cmake/Dist.cmake)
endif()

# ---------------------------------------------------------------------------
# install: Linux-Layout fuer .deb (Prefix /usr) und Flatpak (Prefix /app), Devlog 068.
# Die Exe findet ihre Daten ueber <prefix>/bin/../share/neuland (platform/paths.cpp).
# Windows bleibt beim Ordner-Layout von dist/setup (cmake/Dist.cmake).
# ---------------------------------------------------------------------------
if(UNIX AND NOT APPLE AND NOT EMSCRIPTEN) # Emscripten counts as UNIX
    include(GNUInstallDirs)
    # libstdc++/libgcc statisch: die Exe haengt dann fest nur an glibc. SDL laedt X11, Wayland, Vulkan
    # und Audio ohnehin erst zur Laufzeit per dlopen.
    target_link_options(neuland PRIVATE -static-libstdc++ -static-libgcc)
    set(NEULAND_APP_ID "io.github.theinvisible.Neuland")
    install(TARGETS neuland RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT neuland)
    install(DIRECTORY "${CMAKE_SOURCE_DIR}/assets/" DESTINATION "${CMAKE_INSTALL_DATADIR}/neuland/assets" COMPONENT neuland)
    install(DIRECTORY "${CMAKE_SOURCE_DIR}/shaders/compiled/"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/neuland/shaders/compiled"
            COMPONENT neuland FILES_MATCHING PATTERN "*.spv")   # Linux = Vulkan, DXIL braucht nur Windows (gfx/shader.cpp)
    install(FILES "${CMAKE_SOURCE_DIR}/packaging/linux/${NEULAND_APP_ID}.desktop"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/applications" COMPONENT neuland)
    install(FILES "${CMAKE_SOURCE_DIR}/packaging/linux/${NEULAND_APP_ID}.metainfo.xml"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/metainfo" COMPONENT neuland)
    install(FILES "${CMAKE_SOURCE_DIR}/packaging/linux/${NEULAND_APP_ID}.svg"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps" COMPONENT neuland)
endif()

# ---------------------------------------------------------------------------
# sim_headless: Balancing-CLI ohne SDL (Szenario laden, N Ticks, Lagertabelle / CSV)
# ---------------------------------------------------------------------------
# The headless programs as WebAssembly run in Node and read the real file system. That checks determinism (rule 2) on a
# machine with 32-bit pointers and another libm. main() gets a thread of its own: the one of Node has to stay free to start
# the others.
function(neuland_node_program target)
    if(EMSCRIPTEN)
        target_link_options(${target} PRIVATE -sENVIRONMENT=node,worker -sNODERAWFS -sPROXY_TO_PTHREAD -sEXIT_RUNTIME
            -sINITIAL_MEMORY=256MB -sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=4GB -sSTACK_SIZE=1MB -sDEFAULT_PTHREAD_STACK_SIZE=1MB
            -Wno-pthreads-mem-growth)
    endif()
endfunction()

option(NEULAND_BUILD_TOOLS "Build headless tools (sim_headless)" ON)
if(NEULAND_BUILD_TOOLS)
    add_executable(sim_headless src/tools/sim_headless.cpp)
    target_link_libraries(sim_headless PRIVATE neuland_core)
    set_target_properties(sim_headless PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
    neuland_set_warnings(sim_headless)
    neuland_node_program(sim_headless)
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(NEULAND_BUILD_TESTS)
    enable_testing()
    # sim_host/sim_runner sind SDL-frei und werden deshalb direkt mitkompiliert — sonst waere der
    # Sim-Thread per Konstruktion untestbar (THREADING.md §9), und R10 verlangt Determinismustests
    # mit variierender Nebenlaeufigkeit. Muster wie bei ui/info_model.cpp und audio/soundscape.cpp.
    # platform/keymap.cpp ist SDL-*funktions*frei (nur SDL_keycode.h, ein Enum-Header) und kommt darum wie
    # sim_host/sim_runner direkt mit: die Tabelle Aktion->Taste soll headless pruefbar sein (M22).
    # Test-Dateien je Thema (Review 2026-09, vorher eine Datei mit 12k Zeilen); Helfer in tests/test_common.h.
    set(NEULAND_TEST_FILES tests/test_basics.cpp tests/test_buildings.cpp tests/test_economy.cpp tests/test_ships.cpp
        tests/test_save.cpp tests/test_hud_audio.cpp tests/test_players.cpp tests/test_ai.cpp tests/test_threads.cpp
        tests/test_bigmap_roads.cpp tests/test_terrain.cpp tests/test_trade.cpp tests/test_rotation_anim.cpp
        tests/test_render3d.cpp tests/test_models3d.cpp tests/test_light3d.cpp tests/test_mesh_asset.cpp
        tests/test_i18n.cpp tests/test_roads.cpp tests/test_deposits.cpp tests/test_unlock.cpp tests/test_mine.cpp
        tests/test_ai_growth.cpp tests/test_fish_bread.cpp tests/test_smokehouse.cpp tests/test_felt_hats.cpp
        tests/test_resident_rule.cpp tests/test_house_info.cpp tests/test_safflower.cpp tests/test_paper_mill.cpp
        tests/test_dye_works.cpp tests/test_kite_maker.cpp tests/test_needs.cpp tests/test_cigar_maker.cpp
        tests/test_ai_sea.cpp tests/test_build_menu.cpp tests/test_fields3d.cpp)
    set(NEULAND_TEST_TIME_SCALE 1.0 CACHE STRING "Factor on the time budgets of the tests, for slow machines")
    add_executable(sim_tests tests/test_main.cpp ${NEULAND_TEST_FILES}
                             src/game/terrain3d.cpp src/game/workers.cpp src/game/units.cpp src/game/build_mode.cpp src/gfx/model_mesh.cpp src/gfx/texture_gen.cpp
                             src/ui/info_model.cpp src/ui/minimap_image.cpp src/audio/soundscape.cpp
                             src/game/sim_host.cpp src/game/sim_runner.cpp src/platform/keymap.cpp)
    target_compile_definitions(sim_tests PRIVATE NEULAND_TEST_TIME_SCALE=${NEULAND_TEST_TIME_SCALE})
    target_link_libraries(sim_tests PRIVATE neuland_core doctest::doctest Threads::Threads)
    target_include_directories(sim_tests PRIVATE $<TARGET_PROPERTY:SDL3::SDL3-static,INTERFACE_INCLUDE_DIRECTORIES>)
    neuland_set_warnings(sim_tests)
    neuland_node_program(sim_tests)
    if(MSVC)
        target_compile_options(sim_tests PRIVATE /bigobj) # >65k Sektionen seit den Rodungs-Tests (C1128 im Release)
    endif()
    # One ctest entry per test file, so ctest can run them side by side (the test presets use 4 jobs). Under
    # ThreadSanitizer the whole suite in one process had grown to 30 min (0.3.0). doctest picks the cases by the
    # file they are in; a file name ends the pattern, so test_ai.cpp does not take test_ai_sea.cpp along.
    # Single cases that alone outweigh a whole file get an entry of their own (NEULAND_SLOW_TESTS, doctest name
    # patterns without commas) and are left out of their file's entry: every case runs exactly once. A renamed
    # case falls back into its file's entry, nothing is lost.
    set(NEULAND_SLOW_TESTS "m20: profil-wirkung*")
    list(JOIN NEULAND_SLOW_TESTS "," slow_pattern)
    set(test_names)
    foreach(test_file IN LISTS NEULAND_TEST_FILES)
        get_filename_component(test_stem "${test_file}" NAME_WE)
        add_test(NAME "sim_tests.${test_stem}"
                 COMMAND sim_tests "--source-file=*${test_stem}.cpp" "--test-case-exclude=${slow_pattern}")
        list(APPEND test_names "sim_tests.${test_stem}")
    endforeach()
    set(slow_index 0)
    foreach(slow IN LISTS NEULAND_SLOW_TESTS)
        math(EXPR slow_index "${slow_index} + 1")
        add_test(NAME "sim_tests.slow${slow_index}" COMMAND sim_tests "--test-case=${slow}")
        list(APPEND test_names "sim_tests.slow${slow_index}")
    endforeach()
    # Barrier and thread tests can hang instead of failing. Under TSan the slowest entry takes a few minutes;
    # 30 min is a hang, not a slow run.
    set_tests_properties(${test_names} PROPERTIES TIMEOUT 1800)
endif()
