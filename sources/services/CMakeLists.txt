cmake_minimum_required(VERSION 3.20)

project(cp-services
    LANGUAGES C
)

# TODO:
add_library(${PROJECT_NAME} INTERFACE)

target_include_directories(${PROJECT_NAME} INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(${PROJECT_NAME} INTERFACE
    cp-core
    cp-bsp
    cp-drivers
    free_rtos
)
