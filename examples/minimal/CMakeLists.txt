cmake_minimum_required(VERSION 3.16)
# Keep PlatformIO's existing component paths and use this checkout locally.
get_filename_component(pandacore_dir "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
get_filename_component(pandacore_name "${pandacore_dir}" NAME)
list(APPEND EXTRA_COMPONENT_DIRS "${pandacore_dir}")
set(COMPONENTS main "${pandacore_name}")
if(EXISTS "$ENV{IDF_PATH}/components/__pio_env/CMakeLists.txt")
    # PlatformIO needs this component for its compiler settings.
    list(APPEND COMPONENTS __pio_env)
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(pandacore_minimal)
