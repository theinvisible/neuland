# Weitergabe-Paket: Exe + Laufzeitdaten als ZIP, fuer Tester ohne Entwicklungsumgebung.
#
# Bewusst KEIN Copy nach bin/: paths::init (src/platform/paths.cpp:24) bevorzugt das
# Exe-Verzeichnis, sobald dort ein assets/ liegt. Laege dort eine Kopie, wuerde der Dev-Loop
# "Asset im Source-Tree aendern, Spiel neu starten" still aufhoeren zu funktionieren — die
# Aenderung griffe erst nach dem naechsten Build. Deshalb ein eigener Stage-Ordner, und das
# Target haengt nicht an ALL: es laeuft nur auf Zuruf.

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

add_custom_target(dist
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${ANNO_DIST_STAGE}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${ANNO_DIST_STAGE}"
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:anno>" "${ANNO_DIST_STAGE}/"
    COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_BINARY_DIR}/dist/LIESMICH.txt" "${ANNO_DIST_STAGE}/"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/assets"           "${ANNO_DIST_STAGE}/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_SOURCE_DIR}/shaders/compiled" "${ANNO_DIST_STAGE}/shaders/compiled"
    COMMAND ${CMAKE_COMMAND} -E chdir "${CMAKE_BINARY_DIR}/dist"
            ${CMAKE_COMMAND} -E tar cf "${ANNO_DIST_NAME}.zip" --format=zip -- "${ANNO_DIST_NAME}"
    COMMAND ${CMAKE_COMMAND} -E echo "dist: ${CMAKE_BINARY_DIR}/dist/${ANNO_DIST_NAME}.zip"
    COMMENT "Weitergabe-Paket ${ANNO_DIST_NAME}.zip"
    VERBATIM)

# add_custom_target(... DEPENDS) meint Dateien, nicht Targets — Reihenfolge nur ueber add_dependencies.
add_dependencies(dist anno)
if(TARGET shaders)
    add_dependencies(dist shaders)  # Shaders.cmake:72, existiert nur wenn dxc gefunden wurde
endif()
