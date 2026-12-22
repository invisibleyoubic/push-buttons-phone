cmake_minimum_required(VERSION 3.20)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

project(push-buttons-phone
    LANGUAGES C ASM
)

include(${CMAKE_CURRENT_SOURCE_DIR}/../cmake/warnings.cmake)

add_subdirectory(deps)
add_subdirectory(core)
add_subdirectory(bsp)
add_subdirectory(drivers)
add_subdirectory(services)
add_subdirectory(ui)
add_subdirectory(app)
