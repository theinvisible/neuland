# Uebernimmt einen frisch kompilierten Shader-Blob nach shaders/compiled — aber nur, wenn sich der Code wirklich
# geaendert hat. Laeuft im Skriptmodus aus cmake/Shaders.cmake:
#
#   cmake -DDXC=<dxc> -DNEW=<build/.../x.dxil> -DOLD=<shaders/compiled/x.dxil> -P cmake/ShaderSync.cmake
#
# Hintergrund: DXIL traegt die Kennung des Compilers ("dxcoob 1.9.2609.5 (...)") und einen Hash ueber den ganzen
# Inhalt. Zwei dxc-Versionen (Windows-Rechner, Linux-Rechner) erzeugen fuer denselben Code also andere Bytes, und
# jeder Build haette die eingecheckte Fassung des anderen ueberschrieben. Verglichen wird darum die Disassembly ohne
# diese beiden Zeilen. SPIR-V traegt keine solche Kennung und wird Byte fuer Byte verglichen.
cmake_minimum_required(VERSION 3.24) # wie das Projekt; file(COPY_FILE) braucht 3.21

foreach(var NEW OLD)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "ShaderSync: ${var} fehlt")
    endif()
endforeach()
if(NOT EXISTS "${NEW}")
    message(FATAL_ERROR "ShaderSync: ${NEW} gibt es nicht")
endif()

get_filename_component(_name "${OLD}" NAME)

function(_take why)
    file(COPY_FILE "${NEW}" "${OLD}")
    message(STATUS "shaders/compiled/${_name} aktualisiert (${why})")
endfunction()

if(NOT EXISTS "${OLD}")
    _take("neu")
    return()
endif()

if(NOT NEW MATCHES "\\.dxil$")
    file(SHA256 "${NEW}" _a)
    file(SHA256 "${OLD}" _b)
    if(NOT _a STREQUAL _b)
        _take("Code geaendert")
    endif()
    return()
endif()

if(NOT DEFINED DXC)
    message(FATAL_ERROR "ShaderSync: DXC fehlt (fuer den Vergleich von DXIL)")
endif()

# Disassembly ohne Compiler-Kennung und Hash; leer, wenn dxc die Datei nicht lesen kann.
function(_listing file out)
    execute_process(COMMAND "${DXC}" -dumpbin "${file}" RESULT_VARIABLE rc OUTPUT_VARIABLE text ERROR_QUIET)
    if(NOT rc EQUAL 0)
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    string(REPLACE "\r" "" text "${text}")
    string(REGEX REPLACE "; shader hash: [^\n]*" "" text "${text}")
    string(REGEX REPLACE "![0-9]+ = !{!\"dxc[^\n]*" "" text "${text}")
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

_listing("${NEW}" _new)
_listing("${OLD}" _old)
if(_new STREQUAL "")
    message(FATAL_ERROR "ShaderSync: dxc kann ${NEW} nicht disassemblieren")
endif()
if(_old STREQUAL "")
    _take("eingecheckte Fassung unlesbar")
elseif(NOT _new STREQUAL _old)
    _take("Code geaendert")
endif()
