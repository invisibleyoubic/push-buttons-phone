cmake_minimum_required(VERSION 3.20)

project(cp-bsp
    LANGUAGES C
)

add_library(${PROJECT_NAME} INTERFACE)

target_include_directories(${PROJECT_NAME} INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(${PROJECT_NAME} INTERFACE
    cp-core
)

set(BOARD "blackpill_f411" CACHE STRING "Board: a directory name in sources/bsp")

if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/${BOARD}/CMakeLists.txt)
    message(FATAL_ERROR
        "Unknown board '${BOARD}': no sources/bsp/${BOARD}/CMakeLists.txt")
endif()

message(STATUS "Board: ${BOARD}")
add_subdirectory(${BOARD})
