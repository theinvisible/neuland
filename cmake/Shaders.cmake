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
list(APPEND _dxc_hints "${CMAKE_SOURCE_DIR}/tools/dxc/bin/x64") # anderer Ort: ANNO_DXC_DIR setzen
list(APPEND _dxc_hints "${CMAKE_SOURCE_DIR}/tools/dxc/bin")     # Linux-Release: bin/dxc, lib/libdxcompiler.so
if(DEFINED ENV{VULKAN_SDK})
    list(APPEND _dxc_hints "$ENV{VULKAN_SDK}/bin" "$ENV{VULKAN_SDK}/Bin")
endif()
find_program(ANNO_DXC NAMES dxc dxc.exe HINTS ${_dxc_hints} NO_DEFAULT_PATH)
find_program(ANNO_DXC NAMES dxc dxc.exe)

# Der PATH-Fallback findet unter vcvars den Windows-SDK-dxc ("Windows Kits\..."). Der listet -spirv
# zwar in --help, bricht aber zur Laufzeit ab ("SPIR-V CodeGen not available"). Deshalb: Pfad-Filter
# plus echter Probe-Compile; Ergebnis pro Pfad cachen, damit der Probe nicht bei jedem Configure laeuft.
if(ANNO_DXC AND ANNO_DXC MATCHES "Windows Kits")
    message(STATUS "dxc aus dem Windows SDK ignoriert (kein SPIR-V): ${ANNO_DXC}")
    set(ANNO_DXC "" CACHE FILEPATH "dxc mit SPIR-V-Codegen" FORCE)
endif()
if(ANNO_DXC AND NOT ANNO_DXC_PROBED STREQUAL ANNO_DXC)
    set(_probe_src "${CMAKE_BINARY_DIR}/dxc_probe.hlsl")
    set(_probe_out "${CMAKE_BINARY_DIR}/dxc_probe.spv")
    file(WRITE "${_probe_src}" "float4 main() : SV_Position { return float4(0, 0, 0, 1); }\n")
    execute_process(
        COMMAND "${ANNO_DXC}" -T vs_6_0 -E main -spirv -fspv-target-env=vulkan1.1 -Fo "${_probe_out}" "${_probe_src}"
        RESULT_VARIABLE _probe_result
        OUTPUT_QUIET ERROR_VARIABLE _probe_err)
    if(_probe_result EQUAL 0)
        set(ANNO_DXC_PROBED "${ANNO_DXC}" CACHE INTERNAL "dxc-Pfad, dessen SPIR-V-Probe erfolgreich war")
    else()
        string(STRIP "${_probe_err}" _probe_err)
        message(STATUS "dxc ohne SPIR-V-Codegen ignoriert: ${ANNO_DXC} (${_probe_err})")
        set(ANNO_DXC "" CACHE FILEPATH "dxc mit SPIR-V-Codegen" FORCE)
    endif()
endif()

set(ANNO_SHADER_OUTPUTS "")

# anno_add_shader(<basename> <vs|ps> [<include>...])  z.B. anno_add_shader(sprite.vert vs)
function(anno_add_shader name stage)
    if(NOT ANNO_DXC)
        return()
    endif()
    set(src "${ANNO_SHADER_SRC_DIR}/${name}.hlsl")
    set(spv "${ANNO_SHADER_OUT_DIR}/${name}.spv")
    set(dxil "${ANNO_SHADER_OUT_DIR}/${name}.dxil")
    set(profile "${stage}_6_0")
    # Weitere Argumente: eingebundene Dateien (*.hlsli), von denen der Shader abhaengt.
    set(deps "${src}")
    foreach(inc ${ARGN})
        list(APPEND deps "${ANNO_SHADER_SRC_DIR}/${inc}")
    endforeach()
    add_custom_command(
        OUTPUT "${spv}" "${dxil}"
        COMMAND "${ANNO_DXC}" -T ${profile} -E main -spirv -fspv-target-env=vulkan1.1 -Fo "${spv}" "${src}"
        COMMAND "${ANNO_DXC}" -T ${profile} -E main -Wno-ignored-attributes -Fo "${dxil}" "${src}"
        DEPENDS ${deps}
        COMMENT "dxc ${name}"
        VERBATIM)
    set(ANNO_SHADER_OUTPUTS ${ANNO_SHADER_OUTPUTS} "${spv}" "${dxil}" PARENT_SCOPE)
endfunction()

anno_add_shader(sprite.vert vs)
anno_add_shader(sprite.frag ps)
anno_add_shader(mesh.vert vs)      # 3D-Szene (Devlog 052): Gelaende, Wasser, dynamische Flaechen
anno_add_shader(mesh.frag ps scene.hlsli shadow.hlsli)   # seit Devlog 056 mit Schatten und Texturen
anno_add_shader(water3d.frag ps scene.hlsli shadow.hlsli)
anno_add_shader(model.vert vs)     # instanzierte Modelle (Devlog 053)
anno_add_shader(fullscreen.vert vs) # Auswahl-Kontur im Bildraum (Devlog 055)
anno_add_shader(outline.frag ps)
anno_add_shader(mask.frag ps scene.hlsli)
anno_add_shader(depth.frag ps)     # Schattenkarte: nur Tiefe (Devlog 056)

if(ANNO_DXC)
    message(STATUS "dxc: ${ANNO_DXC} — shaders werden bei Aenderung neu kompiliert")
    add_custom_target(shaders DEPENDS ${ANNO_SHADER_OUTPUTS})
else()
    message(STATUS "dxc nicht gefunden — nutze eingecheckte Shader-Blobs aus shaders/compiled")
endif()
