cmake_minimum_required(VERSION 3.20)

project(cp-app
    LANGUAGES C
)

set(FIRMWARE ${CMAKE_PROJECT_NAME})

add_executable(${FIRMWARE}
    src/main.c
    # src/hooks.c
)

target_include_directories(${FIRMWARE} PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(${FIRMWARE} PRIVATE
    cp-warnings
    cp-core
    cp-board
    free_rtos
)

target_link_options(${FIRMWARE} PRIVATE
    -Wl,--gc-sections
    -Wl,-Map=${CMAKE_BINARY_DIR}/${FIRMWARE}.map
)

set_target_properties(${FIRMWARE} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)
