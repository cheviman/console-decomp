# Name:        libraries_out.cmake
# Description: takes libraries the port answers whole out of an Xbox game's build, leaving a file of traps
#              in place of each (tools/libraries_out.py)
# Version:     0.1.0
# Created:     29-11-2026
# Modified:    29-11-2026
# Author:      Sebastian Toyos
#
# xbox_libraries_out(<sources variable>
#     GENERATED <folder>          where each library's recompiled C is, <folder>/<library>.c
#     LIBRARIES <library>...      the libraries out
#     HAND <file>...)             the hand-written sources: a function one of them defines gets no trap
#
# Removes <folder>/<library>.c from the list of sources named and appends the traps' file, written in the
# build folder (xbox_libraries_out/<library>.c) whenever the recompiled C or a hand-written source changes.
# docs/libraries.md has the method.
set(XBOX_LIBRARIES_OUT_TOOL "${CMAKE_CURRENT_LIST_DIR}/../tools/libraries_out.py")

function(xbox_libraries_out SOURCES)
    cmake_parse_arguments(OUT "" "GENERATED" "LIBRARIES;HAND" ${ARGN})
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(sources ${${SOURCES}})
    foreach(library ${OUT_LIBRARIES})
        set(generated "${OUT_GENERATED}/${library}.c")
        set(traps "${CMAKE_BINARY_DIR}/xbox_libraries_out/${library}.c")
        list(REMOVE_ITEM sources "${generated}")
        add_custom_command(
            OUTPUT "${traps}"
            COMMAND Python3::Interpreter "${XBOX_LIBRARIES_OUT_TOOL}" "${generated}" "${traps}" ${OUT_HAND}
            DEPENDS "${generated}" "${XBOX_LIBRARIES_OUT_TOOL}" ${OUT_HAND}
            COMMENT "${library} out of the build: its traps"
            VERBATIM)
        list(APPEND sources "${traps}")
    endforeach()
    set(${SOURCES} ${sources} PARENT_SCOPE)
endfunction()
