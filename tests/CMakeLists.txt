cmake_minimum_required(VERSION 3.20)

project(push-buttons-phone-tests
    LANGUAGES C
)

set(REPO_DIR ${CMAKE_CURRENT_SOURCE_DIR}/..)

include(${REPO_DIR}/cmake/warnings.cmake)

enable_testing()

add_subdirectory(${REPO_DIR}/sources/core ${CMAKE_BINARY_DIR}/core)

add_executable(test_core
    test_core.c
)

target_link_libraries(test_core PRIVATE
    cp-warnings
    cp-core
)

add_test(NAME core COMMAND test_core)
