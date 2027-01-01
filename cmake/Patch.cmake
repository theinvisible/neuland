cmake_minimum_required(VERSION 3.24)
# Applies PATCH in the current folder; does nothing if it is already in there. Nobody else may change these sources.
find_package(Git REQUIRED)
# Without this git takes the folder for a part of our own repository and skips the patch.
set(ENV{GIT_CEILING_DIRECTORIES} "${CMAKE_CURRENT_BINARY_DIR}/..")
execute_process(COMMAND "${GIT_EXECUTABLE}" apply --reverse --check "${PATCH}" RESULT_VARIABLE _open OUTPUT_QUIET ERROR_QUIET)
if(_open)
    execute_process(COMMAND "${GIT_EXECUTABLE}" apply --ignore-whitespace "${PATCH}" RESULT_VARIABLE _failed)
    if(_failed)
        message(FATAL_ERROR "${PATCH} does not fit. If it has changed, delete the folder _deps in the build folder.")
    endif()
endif()
