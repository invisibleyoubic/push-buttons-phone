cmake_minimum_required(VERSION 3.20)

project(u8g2
    LANGUAGES C
)

file(GLOB COMPONENT_SRCS csrc/*.c)
file(GLOB COMPONENT_HDRS csrc/*.h)

add_library(${PROJECT_NAME} STATIC
    ${COMPONENT_SRCS}
)

target_include_directories(${PROJECT_NAME} PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/csrc
)
