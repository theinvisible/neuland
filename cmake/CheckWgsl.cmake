# cmake -DDIR=<shaders/compiled> -P cmake/CheckWgsl.cmake
# Every .wgsl names the SPIR-V it was made from (tools/make-wgsl.mjs). Somebody who changes a shader without having tint
# updates only .spv and .dxil; the browser version would then silently draw with the old shader.
cmake_minimum_required(VERSION 3.24)
file(GLOB _shaders "${DIR}/*.spv")
foreach(_spv IN LISTS _shaders)
    string(REGEX REPLACE "\\.spv$" ".wgsl" _wgsl "${_spv}")
    file(SHA256 "${_spv}" _hash)
    set(_first "")
    if(EXISTS "${_wgsl}")
        file(STRINGS "${_wgsl}" _first LIMIT_COUNT 1)
    endif()
    if(NOT _first STREQUAL "// spv ${_hash}")
        message(FATAL_ERROR "${_wgsl} is older than its shader: run node tools/make-wgsl.mjs (needs tint, see README.md)")
    endif()
endforeach()
