cmake_minimum_required(VERSION 3.20)

project(free_rtos
    LANGUAGES C
)

add_library(${PROJECT_NAME} STATIC
    src/tasks.c
    src/queue.c
    src/list.c
    src/timers.c
    src/stream_buffer.c
    src/event_groups.c

    portable/GCC/ARM_CM4F/port.c
    portable/MemMang/heap_4.c
)

target_include_directories(${PROJECT_NAME} PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/portable/GCC/ARM_CM4F
)

target_link_libraries(${PROJECT_NAME} PUBLIC
    freertos_config
)
