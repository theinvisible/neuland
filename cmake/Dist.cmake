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
#   setup       baut daraus mit Inno Setup eine Setup-EXE (installer/neuland.iss)

if(WIN32)
    set(NEULAND_DIST_PLATFORM "win64")
    set(NEULAND_DIST_EOL WIN32)   # der Tester oeffnet LIESMICH.txt im Notepad
else()
    set(NEULAND_DIST_PLATFORM "linux64")
    set(NEULAND_DIST_EOL UNIX)
endif()
set(NEULAND_DIST_NAME  "neuland-${PROJECT_VERSION}-${NEULAND_DIST_PLATFORM}")
set(NEULAND_DIST_STAGE "${CMAKE_BINARY_DIR}/dist/${NEULAND_DIST_NAME}")

configure_file("${CMAKE_SOURCE_DIR}/cmake/LIESMICH.txt.in"
               "${CMAKE_BINARY_DIR}/dist/LIESMICH.txt" @ONLY NEWLINE_STYLE ${NEULAND_DIST_EOL})

add_custom_target(dist-stage
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${NEULAND_DIST_STAGE}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${NEULAND_DIST_STAGE}"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:neuland>" "${NEULAND_DIST_STAGE}/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/dist/LIESMICH.txt" "${NEULAND_DIST_STAGE}/"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/assets"           "${NEULAND_DIST_STAGE}/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/shaders/compiled" "${NEULAND_DIST_STAGE}/shaders/compiled"
    COMMENT "Weitergabe-Ordner ${NEULAND_DIST_NAME}"
    VERBATIM)

# add_custom_target(... DEPENDS) meint Dateien, nicht Targets — Reihenfolge nur ueber add_dependencies.
add_dependencies(dist-stage neuland)
if(TARGET shaders)
    add_dependencies(dist-stage shaders)  # Shaders.cmake:72, existiert nur wenn dxc gefunden wurde
endif()

add_custom_target(dist
    COMMAND ${CMAKE_COMMAND} -E chdir "${CMAKE_BINARY_DIR}/dist"
            ${CMAKE_COMMAND} -E tar cf "${NEULAND_DIST_NAME}.zip" --format=zip -- "${NEULAND_DIST_NAME}"
    COMMAND ${CMAKE_COMMAND} -E echo "dist: ${CMAKE_BINARY_DIR}/dist/${NEULAND_DIST_NAME}.zip"
    COMMENT "Weitergabe-Paket ${NEULAND_DIST_NAME}.zip"
    VERBATIM)
add_dependencies(dist dist-stage)

# Setup-EXE (Inno Setup 6). ISCC liegt selten im PATH: der Inno-Installer legt es per Benutzer unter
# %LOCALAPPDATA%\Programs ab, per Admin unter Program Files. NEULAND_INNO_DIR zeigt auf einen anderen Ort.
if(WIN32)
    set(_neuland_pf86 "ProgramFiles(x86)")
    find_program(NEULAND_ISCC ISCC
        HINTS "$ENV{NEULAND_INNO_DIR}"
              "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6"
              "$ENV{ProgramFiles}/Inno Setup 6"
              "$ENV{${_neuland_pf86}}/Inno Setup 6"
        DOC "Inno-Setup-Compiler fuer das setup-Target")
    if(NEULAND_ISCC)
        message(STATUS "Inno Setup: ${NEULAND_ISCC} (Target setup)")
        file(TO_NATIVE_PATH "${NEULAND_DIST_STAGE}"        _neuland_stage_native)
        file(TO_NATIVE_PATH "${CMAKE_BINARY_DIR}/dist"  _neuland_out_native)
        add_custom_target(setup
            COMMAND "${NEULAND_ISCC}" /Q
                    "/DAppVersion=${PROJECT_VERSION}"
                    "/DStageDir=${_neuland_stage_native}"
                    "/DOutputDir=${_neuland_out_native}"
                    "/DOutputBase=${NEULAND_DIST_NAME}-setup"
                    "${CMAKE_SOURCE_DIR}/installer/neuland.iss"
            COMMAND ${CMAKE_COMMAND} -E echo "setup: ${CMAKE_BINARY_DIR}/dist/${NEULAND_DIST_NAME}-setup.exe"
            COMMENT "Setup-EXE ${NEULAND_DIST_NAME}-setup.exe"
            VERBATIM)
        add_dependencies(setup dist-stage)
    else()
        message(STATUS "Inno Setup nicht gefunden - kein Target setup (NEULAND_INNO_DIR auf den Ordner mit ISCC.exe setzen)")
    endif()
endif()
