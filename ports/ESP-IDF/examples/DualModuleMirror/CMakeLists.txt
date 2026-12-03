cmake_minimum_required(VERSION 3.16)

# Build from this source tree; registry installs do not need this line.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../i2c_microsd_expansion")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(dualmodulemirror)
