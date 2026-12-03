cmake_minimum_required(VERSION 3.16)

# When building from this source tree, point at the sibling component.
# Installed-from-registry users do not need this line (the managed component
# is placed in managed_components/ automatically).
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../i2c_microsd_expansion")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(i2c_microsd_expansion_basic)
