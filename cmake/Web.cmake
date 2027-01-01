# The browser version (devlog 110): neuland.js + .wasm + .data and the page around them, all in ${CMAKE_BINARY_DIR}/web.
# Start it with: node tools/serve.mjs
set(_out "${CMAKE_BINARY_DIR}/web")
set_target_properties(neuland PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${_out}")
target_link_options(neuland PRIVATE
    -sJSPI                      # lets main() wait for the browser without rewriting all code (Asyncify)
    -sENVIRONMENT=web,worker
    -sMODULARIZE -sEXPORT_NAME=createNeuland
    -sINVOKE_RUN=0              # the page first brings back the savegames
    -sEXPORTED_RUNTIME_METHODS=callMain,FS,IDBFS,HEAPU8
    -lidbfs.js
    -sINITIAL_MEMORY=256MB -sALLOW_MEMORY_GROWTH -sMAXIMUM_MEMORY=2GB
    -sSTACK_SIZE=1MB -sDEFAULT_PTHREAD_STACK_SIZE=1MB # as on Windows
    -sMALLOC=mimalloc           # the default one makes all threads wait for each other
    # Sim thread + one planner per opponent (sim::kMaxPlayers - 1). They have to exist beforehand: a new one would need the
    # browser, while the game waits for the sim (SimRunner::runTicks) - for good.
    -sPTHREAD_POOL_SIZE=8
    --profiling-funcs           # names in the messages when something goes wrong
    -Wno-pthreads-mem-growth)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_link_options(neuland PRIVATE -sASSERTIONS=2 -gsource-map)
endif()

# Game data as one file that is there before main(), at the same paths as next to the exe (platform/paths.cpp: base path "/").
# Without the music, two thirds of everything: the page fetches it while the game already runs.
target_link_options(neuland PRIVATE
    "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/assets@/assets"
    "SHELL:--preload-file ${CMAKE_SOURCE_DIR}/shaders/compiled@/shaders/compiled"
    "SHELL:--exclude-file */audio/music/* --exclude-file *.spv --exclude-file *.dxil --exclude-file *.md")
file(GLOB_RECURSE _data CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/assets/*" "${CMAKE_SOURCE_DIR}/shaders/compiled/*.wgsl")
set(_page "${CMAKE_SOURCE_DIR}/web/index.html")
set_property(TARGET neuland APPEND PROPERTY LINK_DEPENDS "${_data}" "${_page}" "${CMAKE_SOURCE_DIR}/cmake/CheckWgsl.cmake")

add_custom_command(TARGET neuland PRE_LINK
    COMMAND "${CMAKE_COMMAND}" "-DDIR=${CMAKE_SOURCE_DIR}/shaders/compiled" -P "${CMAKE_SOURCE_DIR}/cmake/CheckWgsl.cmake" VERBATIM)
add_custom_command(TARGET neuland POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_page}" "${_out}/index.html"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_SOURCE_DIR}/assets/audio/music" "${_out}/music" VERBATIM)
