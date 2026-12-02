# Phosphor firmware, an ESP-IDF project (see build.sh at the top of the repository).
cmake_minimum_required(VERSION 3.22)

# The version the firmware reports (/status, the log, Improv, the installer): -DPHOSPHOR_VERSION=... (build.sh passes it on
# every build, CI the tag name), else `git describe --tags --always` at configure time, else "dev".
if(PHOSPHOR_VERSION)
  set(PROJECT_VER "${PHOSPHOR_VERSION}")
else()
  execute_process(COMMAND git describe --tags --always WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
                  OUTPUT_VARIABLE PROJECT_VER OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE git_rc)
  if(NOT git_rc EQUAL 0 OR PROJECT_VER STREQUAL "")
    set(PROJECT_VER "dev")
  endif()
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(phosphor)
