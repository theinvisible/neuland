# HLSL -> SPIR-V (Vulkan) + DXIL (D3D12) via dxc. Die Blobs liegen eingecheckt in shaders/compiled,
# damit der Build auch ohne dxc funktioniert. Wenn dxc gefunden wird, werden sie bei Aenderung neu gebaut:
# dxc schreibt ins Build-Verzeichnis, cmake/ShaderSync.cmake uebernimmt einen Blob nach shaders/compiled nur, wenn
# sich der Code geaendert hat — eine andere dxc-Version (andere Kennung im DXIL) aendert die eingecheckten Dateien
# nicht mehr.

set(NEULAND_SHADER_SRC_DIR "${CMAKE_SOURCE_DIR}/shaders")
set(NEULAND_SHADER_OUT_DIR "${CMAKE_SOURCE_DIR}/shaders/compiled")
set(NEULAND_SHADER_BUILD_DIR "${CMAKE_BINARY_DIR}/shaders") # frisch kompiliert, vor dem Abgleich

# Reihenfolge: expliziter Ordner (NEULAND_DXC_DIR), Repo-lokal, Vulkan SDK, Standardpfad.
# ACHTUNG: der dxc aus dem Windows SDK hat KEIN SPIR-V-Codegen — den offiziellen Release von
# https://github.com/microsoft/DirectXShaderCompiler/releases nehmen (enthaelt dxc.exe + dxil.dll).
set(_dxc_hints "")
if(DEFINED ENV{NEULAND_DXC_DIR})
    list(APPEND _dxc_hints "$ENV{NEULAND_DXC_DIR}")
endif()
list(APPEND _dxc_hints "${CMAKE_SOURCE_DIR}/tools/dxc/bin/x64") # anderer Ort: NEULAND_DXC_DIR setzen
list(APPEND _dxc_hints "${CMAKE_SOURCE_DIR}/tools/dxc/bin")     # Linux-Release: bin/dxc, lib/libdxcompiler.so
if(DEFINED ENV{VULKAN_SDK})
    list(APPEND _dxc_hints "$ENV{VULKAN_SDK}/bin" "$ENV{VULKAN_SDK}/Bin")
endif()
find_program(NEULAND_DXC NAMES dxc dxc.exe HINTS ${_dxc_hints} NO_DEFAULT_PATH)
find_program(NEULAND_DXC NAMES dxc dxc.exe)

# Der PATH-Fallback findet unter vcvars den Windows-SDK-dxc ("Windows Kits\..."). Der listet -spirv
# zwar in --help, bricht aber zur Laufzeit ab ("SPIR-V CodeGen not available"). Deshalb: Pfad-Filter
# plus echter Probe-Compile; Ergebnis pro Pfad cachen, damit der Probe nicht bei jedem Configure laeuft.
if(NEULAND_DXC AND NEULAND_DXC MATCHES "Windows Kits")
    message(STATUS "dxc aus dem Windows SDK ignoriert (kein SPIR-V): ${NEULAND_DXC}")
    set(NEULAND_DXC "" CACHE FILEPATH "dxc mit SPIR-V-Codegen" FORCE)
endif()
if(NEULAND_DXC AND NOT NEULAND_DXC_PROBED STREQUAL NEULAND_DXC)
    set(_probe_src "${CMAKE_BINARY_DIR}/dxc_probe.hlsl")
    set(_probe_out "${CMAKE_BINARY_DIR}/dxc_probe.spv")
    file(WRITE "${_probe_src}" "float4 main() : SV_Position { return float4(0, 0, 0, 1); }\n")
    execute_process(
        COMMAND "${NEULAND_DXC}" -T vs_6_0 -E main -spirv -fspv-target-env=vulkan1.1 -Fo "${_probe_out}" "${_probe_src}"
        RESULT_VARIABLE _probe_result
        OUTPUT_QUIET ERROR_VARIABLE _probe_err)
    if(_probe_result EQUAL 0)
        set(NEULAND_DXC_PROBED "${NEULAND_DXC}" CACHE INTERNAL "dxc-Pfad, dessen SPIR-V-Probe erfolgreich war")
    else()
        string(STRIP "${_probe_err}" _probe_err)
        message(STATUS "dxc ohne SPIR-V-Codegen ignoriert: ${NEULAND_DXC} (${_probe_err})")
        set(NEULAND_DXC "" CACHE FILEPATH "dxc mit SPIR-V-Codegen" FORCE)
    endif()
endif()

set(NEULAND_SHADER_OUTPUTS "")

# neuland_add_shader(<basename> <vs|ps> [<include>...])  z.B. neuland_add_shader(sprite.vert vs)
function(neuland_add_shader name stage)
    if(NOT NEULAND_DXC)
        return()
    endif()
    set(src "${NEULAND_SHADER_SRC_DIR}/${name}.hlsl")
    set(spv "${NEULAND_SHADER_BUILD_DIR}/${name}.spv")
    set(dxil "${NEULAND_SHADER_BUILD_DIR}/${name}.dxil")
    set(sync "${CMAKE_SOURCE_DIR}/cmake/ShaderSync.cmake")
    set(profile "${stage}_6_0")
    # Weitere Argumente: eingebundene Dateien (*.hlsli), von denen der Shader abhaengt.
    set(deps "${src}")
    foreach(inc ${ARGN})
        list(APPEND deps "${NEULAND_SHADER_SRC_DIR}/${inc}")
    endforeach()
    add_custom_command(
        OUTPUT "${spv}" "${dxil}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${NEULAND_SHADER_BUILD_DIR}"
        COMMAND "${NEULAND_DXC}" -T ${profile} -E main -spirv -fspv-target-env=vulkan1.1 -Fo "${spv}" "${src}"
        COMMAND "${NEULAND_DXC}" -T ${profile} -E main -Wno-ignored-attributes -Fo "${dxil}" "${src}"
        COMMAND "${CMAKE_COMMAND}" -DNEW=${spv} -DOLD=${NEULAND_SHADER_OUT_DIR}/${name}.spv -P "${sync}"
        COMMAND "${CMAKE_COMMAND}" -DDXC=${NEULAND_DXC} -DNEW=${dxil} -DOLD=${NEULAND_SHADER_OUT_DIR}/${name}.dxil -P "${sync}"
        DEPENDS ${deps} "${sync}"
        COMMENT "dxc ${name}"
        VERBATIM)
    set(NEULAND_SHADER_OUTPUTS ${NEULAND_SHADER_OUTPUTS} "${spv}" "${dxil}" PARENT_SCOPE)
endfunction()

neuland_add_shader(sprite.vert vs)
neuland_add_shader(sprite.frag ps)
neuland_add_shader(mesh.vert vs)      # 3D-Szene (Devlog 052): Gelaende, Wasser, dynamische Flaechen
neuland_add_shader(mesh.frag ps scene.hlsli shadow.hlsli)   # seit Devlog 056 mit Schatten und Texturen
neuland_add_shader(water3d.frag ps scene.hlsli shadow.hlsli)
neuland_add_shader(model.vert vs)     # instanzierte Modelle (Devlog 053)
neuland_add_shader(fullscreen.vert vs) # Auswahl-Kontur im Bildraum (Devlog 055)
neuland_add_shader(outline.frag ps)
neuland_add_shader(mask.frag ps scene.hlsli)
neuland_add_shader(depth.frag ps)     # Schattenkarte: nur Tiefe (Devlog 056)

if(NEULAND_DXC)
    message(STATUS "dxc: ${NEULAND_DXC} — shaders werden bei Aenderung neu kompiliert")
    add_custom_target(shaders DEPENDS ${NEULAND_SHADER_OUTPUTS})
else()
    message(STATUS "dxc nicht gefunden — nutze eingecheckte Shader-Blobs aus shaders/compiled")
endif()
