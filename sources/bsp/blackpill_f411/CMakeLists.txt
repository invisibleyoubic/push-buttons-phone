cmake_minimum_required(VERSION 3.20)

project(cp-board
    LANGUAGES C ASM
)

set(LINKER_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/linker/STM32F411CEUX_FLASH.ld)

target_compile_definitions(stm32_cmsis INTERFACE
    STM32F411xE
)

add_library(freertos_config INTERFACE)

target_include_directories(freertos_config INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include/config
)

add_library(${PROJECT_NAME} OBJECT
    src/board.c
    src/clock.c
    src/gpio.c
    src/i2c.c
    src/uart.c
    src/system_stm32f4xx.c
    startup/startup_stm32f411xe.s
)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(${PROJECT_NAME}
    PUBLIC
        cp-bsp
    PRIVATE
        cp-warnings
        freertos_config
        stm32_ll
)

target_link_options(${PROJECT_NAME} INTERFACE
    -T${LINKER_SCRIPT}
)

set_target_properties(${PROJECT_NAME} PROPERTIES
    INTERFACE_LINK_DEPENDS ${LINKER_SCRIPT}
)
