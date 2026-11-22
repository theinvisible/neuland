# Weitergabe-Paket: Exe + Laufzeitdaten als ZIP (dist) bzw. Setup-EXE (setup, nur Windows),
# fuer Tester ohne Entwicklungsumgebung.
#
# Bewusst KEIN Copy nach bin/: paths::init (src/platform/paths.cpp:24) bevorzugt das
# Exe-Verzeichnis, sobald dort ein assets/ liegt. Laege dort eine Kopie, wuerde der Dev-Loop
# "Asset im Source-Tree aendern, Spiel neu starten" still aufhoeren zu funktionieren — die
# Aenderung griffe erst nach dem naechsten Build. Deshalb ein eigener Stage-Ordner, und die
# Targets haengen nicht an ALL: sie laufen nur auf Zuruf.
#
#   dist-stage  fuellt build/<preset>/dist/<name>/ (Exe, LIESMICH, assets, shaders/compiled)
#   dist        packt den Stage-Ordner als ZIP
#   setup       baut daraus mit Inno Setup eine Setup-EXE (installer/anno.iss)

if(WIN32)
    set(ANNO_DIST_PLATFORM "win64")
    set(ANNO_DIST_EOL WIN32)   # der Tester oeffnet LIESMICH.txt im Notepad
else()
    set(ANNO_DIST_PLATFORM "linux64")
    set(ANNO_DIST_EOL UNIX)
endif()
set(ANNO_DIST_NAME  "anno-${PROJECT_VERSION}-${ANNO_DIST_PLATFORM}")
set(ANNO_DIST_STAGE "${CMAKE_BINARY_DIR}/dist/${ANNO_DIST_NAME}")

configure_file("${CMAKE_SOURCE_DIR}/cmake/LIESMICH.txt.in"
               "${CMAKE_BINARY_DIR}/dist/LIESMICH.txt" @ONLY NEWLINE_STYLE ${ANNO_DIST_EOL})

add_custom_target(dist-stage
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${ANNO_DIST_STAGE}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${ANNO_DIST_STAGE}"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:anno>" "${ANNO_DIST_STAGE}/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/dist/LIESMICH.txt" "${ANNO_DIST_STAGE}/"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/assets"           "${ANNO_DIST_STAGE}/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/shaders/compiled" "${ANNO_DIST_STAGE}/shaders/compiled"
    COMMENT "Weitergabe-Ordner ${ANNO_DIST_NAME}"
    VERBATIM)

# add_custom_target(... DEPENDS) meint Dateien, nicht Targets — Reihenfolge nur ueber add_dependencies.
add_dependencies(dist-stage anno)
if(TARGET shaders)
    add_dependencies(dist-stage shaders)  # Shaders.cmake:72, existiert nur wenn dxc gefunden wurde
endif()

add_custom_target(dist
    COMMAND ${CMAKE_COMMAND} -E chdir "${CMAKE_BINARY_DIR}/dist"
            ${CMAKE_COMMAND} -E tar cf "${ANNO_DIST_NAME}.zip" --format=zip -- "${ANNO_DIST_NAME}"
    COMMAND ${CMAKE_COMMAND} -E echo "dist: ${CMAKE_BINARY_DIR}/dist/${ANNO_DIST_NAME}.zip"
    COMMENT "Weitergabe-Paket ${ANNO_DIST_NAME}.zip"
    VERBATIM)
add_dependencies(dist dist-stage)

# Setup-EXE (Inno Setup 6). ISCC liegt selten im PATH: der Inno-Installer legt es per Benutzer unter
# %LOCALAPPDATA%\Programs ab, per Admin unter Program Files. ANNO_INNO_DIR zeigt auf einen anderen Ort.
if(WIN32)
    set(_anno_pf86 "ProgramFiles(x86)")
    find_program(ANNO_ISCC ISCC
        HINTS "$ENV{ANNO_INNO_DIR}"
              "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6"
              "$ENV{ProgramFiles}/Inno Setup 6"
              "$ENV{${_anno_pf86}}/Inno Setup 6"
        DOC "Inno-Setup-Compiler fuer das setup-Target")
    if(ANNO_ISCC)
        message(STATUS "Inno Setup: ${ANNO_ISCC} (Target setup)")
        file(TO_NATIVE_PATH "${ANNO_DIST_STAGE}"        _anno_stage_native)
        file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/dist"  _anno_out_native)
        add_custom_target(setup
            COMMAND "${ANNO_ISCC}" /Q
                    "/DAppVersion=${PROJECT_VERSION}"
                    "/DStageDir=${_anno_stage_native}"
                    "/DOutputDir=${_anno_out_native}"
                    "/DOutputBase=${ANNO_DIST_NAME}-setup"
                    "${CMAKE_SOURCE_DIR}/installer/anno.iss"
            COMMAND ${CMAKE_COMMAND} -E echo "setup: ${CMAKE_BINARY_DIR}/dist/${ANNO_DIST_NAME}-setup.exe"
            COMMENT "Setup-EXE ${ANNO_DIST_NAME}-setup.exe"
            VERBATIM)
        add_dependencies(setup dist-stage)
    else()
        message(STATUS "Inno Setup nicht gefunden - kein Target setup (ANNO_INNO_DIR auf den Ordner mit ISCC.exe setzen)")
    endif()
endif()
