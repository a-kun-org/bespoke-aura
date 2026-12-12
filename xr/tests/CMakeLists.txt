# Host-side tests of the shell's pure logic (cables, hysteresis, value drag, wall mapping, pointer state machine).
# Not part of the Android build. From the repository root:
#   cmake -S xr/tests -B build/xr-tests && cmake --build build/xr-tests --config Release && ctest --test-dir build/xr-tests -C Release --output-on-failure
cmake_minimum_required(VERSION 3.16)
project(bespoke_xr_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(XR_SRC ${CMAKE_CURRENT_LIST_DIR}/../src)
# XRPointerTypes.h: the plain types shared with the engine (the fork's Source directory, no other dependencies)
set(FORK_SRC ${CMAKE_CURRENT_LIST_DIR}/../../external/BespokeSynth/Source CACHE PATH "the fork Source directory")

add_executable(xr_tests
    ${CMAKE_CURRENT_LIST_DIR}/tests.cpp
    ${XR_SRC}/PointerInput.cpp)
target_include_directories(xr_tests PRIVATE ${XR_SRC} ${FORK_SRC})

enable_testing()
add_test(NAME xr_tests COMMAND xr_tests)
