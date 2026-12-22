cmake_minimum_required(VERSION 3.20)

add_library(cp-warnings INTERFACE)

target_compile_options(cp-warnings INTERFACE
    $<$<COMPILE_LANGUAGE:C>:
        -Wall
        -Wextra
        -Wpedantic
        -Werror

        -Wshadow
        -Wconversion
        -Wsign-conversion
        -Wcast-align
        -Wcast-qual
        -Wpointer-arith
        -Wstrict-prototypes
        -Wmissing-prototypes
        -Wmissing-declarations
        -Wredundant-decls
        -Wundef
        -Wformat=2
        -Wformat-security
        -Wswitch-enum
        -Wdouble-promotion
    >
)
