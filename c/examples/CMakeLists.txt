cmake_minimum_required(VERSION 3.20)
project(kui_c_full_profile_examples LANGUAGES C)

find_package(KuiC CONFIG REQUIRED)

# The quickstart list (and its size) comes from quickstart.json beside this file;
# see kui_c_quickstart.cmake. Every program is kui_c_example_<name>.
include("${CMAKE_CURRENT_LIST_DIR}/kui_c_quickstart.cmake")
kui_c_add_quickstart_examples("${CMAKE_CURRENT_LIST_DIR}" KuiC::C KUI_C_PACKAGE_EXAMPLE_TARGETS)
foreach(_target IN LISTS KUI_C_PACKAGE_EXAMPLE_TARGETS)
    kui_c_copy_runtime_dlls(${_target})
    if(MSVC)
        target_compile_options(${_target} PRIVATE /utf-8 /W4)
    endif()
endforeach()

list(LENGTH KUI_C_PACKAGE_EXAMPLE_TARGETS _count)
message(STATUS "KuiC package: ${_count} pure-C quickstart examples")
