# HLSL -> SPIR-V (Vulkan) + DXIL (D3D12) via dxc. Die Blobs liegen eingecheckt in shaders/compiled,
# damit der Build auch ohne dxc funktioniert. Wenn dxc gefunden wird, werden sie bei Aenderung neu gebaut.

set(ANNO_SHADER_SRC_DIR "${CMAKE_SOURCE_DIR}/shaders")
set(ANNO_SHADER_OUT_DIR "${CMAKE_SOURCE_DIR}/shaders/compiled")

# Reihenfolge: expliziter Ordner (ANNO_DXC_DIR), Repo-lokal, Vulkan SDK, Standardpfad.
# ACHTUNG: der dxc aus dem Windows SDK hat KEIN SPIR-V-Codegen — den offiziellen Release von
# https://github.com/microsoft/DirectXShaderCompiler/releases nehmen (enthaelt dxc.exe + dxil.dll).
set(_dxc_hints "")
if(DEFINED ENV{ANNO_DXC_DIR})
    list(APPEND _dxc_hints "$ENV{ANNO_DXC_DIR}")
endif()
list(APPEND _dxc_hints "${CMAKE_SOURCE_DIR}/tools/dxc/bin/x64" "H:/DEV/tools/dxc/bin/x64")
if(DEFINED ENV{VULKAN_SDK})
    list(APPEND _dxc_hints "$ENV{VULKAN_SDK}/bin" "$ENV{VULKAN_SDK}/Bin")
endif()
find_program(ANNO_DXC NAMES dxc dxc.exe HINTS ${_dxc_hints} NO_DEFAULT_PATH)
find_program(ANNO_DXC NAMES dxc dxc.exe)

set(ANNO_SHADER_OUTPUTS "")

# anno_add_shader(<basename> <vs|ps>)  z.B. anno_add_shader(sprite.vert vs)
function(anno_add_shader name stage)
    if(NOT ANNO_DXC)
        return()
    endif()
    set(src "${ANNO_SHADER_SRC_DIR}/${name}.hlsl")
    set(spv "${ANNO_SHADER_OUT_DIR}/${name}.spv")
    set(dxil "${ANNO_SHADER_OUT_DIR}/${name}.dxil")
    set(profile "${stage}_6_0")
    add_custom_command(
        OUTPUT "${spv}" "${dxil}"
        COMMAND "${ANNO_DXC}" -T ${profile} -E main -spirv -fspv-target-env=vulkan1.1 -Fo "${spv}" "${src}"
        COMMAND "${ANNO_DXC}" -T ${profile} -E main -Wno-ignored-attributes -Fo "${dxil}" "${src}"
        DEPENDS "${src}"
        COMMENT "dxc ${name}"
        VERBATIM)
    set(ANNO_SHADER_OUTPUTS ${ANNO_SHADER_OUTPUTS} "${spv}" "${dxil}" PARENT_SCOPE)
endfunction()

anno_add_shader(sprite.vert vs)
anno_add_shader(sprite.frag ps)

if(ANNO_DXC)
    message(STATUS "dxc: ${ANNO_DXC} — shaders werden bei Aenderung neu kompiliert")
    add_custom_target(shaders DEPENDS ${ANNO_SHADER_OUTPUTS})
else()
    message(STATUS "dxc nicht gefunden — nutze eingecheckte Shader-Blobs aus shaders/compiled")
endif()
