# Writes the About card's build header: the short commits of curvy, newui and jitnodes, and the configuration.
# Run on every build by the curvyBuildInfo target (CMakeLists.txt):
#   cmake -DSOURCE_DIR=<repo> -DOUTPUT=<header> -DCONFIG=<config> [-DGIT_EXECUTABLE=<git>] -P curvyBuildInfo.cmake
# The header is rewritten only when its text changes, so a build without a new commit recompiles nothing.

function(curvyShortCommit folder result)
    set(hash "")
    if(GIT_EXECUTABLE)
        execute_process(COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD WORKING_DIRECTORY "${folder}"
                        OUTPUT_VARIABLE hash OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
    set(${result} "${hash}" PARENT_SCOPE)
endfunction()

curvyShortCommit("${SOURCE_DIR}" curvyCommit)
curvyShortCommit("${SOURCE_DIR}/3rdparty/newui" newuiCommit)
curvyShortCommit("${SOURCE_DIR}/3rdparty/jitnodes" jitnodesCommit)
string(TOLOWER "${CONFIG}" config)

set(text "#pragma once\n")
string(APPEND text "#define CURVY_COMMIT \"${curvyCommit}\"\n")
string(APPEND text "#define CURVY_NEWUI_COMMIT \"${newuiCommit}\"\n")
string(APPEND text "#define CURVY_JITNODES_COMMIT \"${jitnodesCommit}\"\n")
string(APPEND text "#define CURVY_BUILD_CONFIG \"${config}\"\n")

set(old "")
if(EXISTS "${OUTPUT}")
    file(READ "${OUTPUT}" old)
endif()
if(NOT old STREQUAL text)
    file(WRITE "${OUTPUT}" "${text}")
endif()
