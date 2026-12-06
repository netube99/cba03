# Scoped compiler warning & reproducibility targets for project-owned code (BARR-C:2018 alignment).
# Never apply globally; link explicitly to self-written targets only.

option(ENABLE_WERROR "Treat compiler warnings as errors on project targets" OFF)
set(KEEL_STACK_USAGE_LIMIT "" CACHE STRING "Optional per-function stack usage limit override (bytes)")

# Reproducible build path mapping (strips host absolute paths from __FILE__ & debug info).
add_library(keel_repro_flags INTERFACE)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(keel_repro_flags INTERFACE
        "-fmacro-prefix-map=${CMAKE_SOURCE_DIR}=."
        "-fdebug-prefix-map=${CMAKE_SOURCE_DIR}=."
    )
endif()

add_library(project_warnings INTERFACE)

if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(project_warnings INTERFACE
        -Wall
        -Wextra
        -Wshadow
        -Wundef
        -Wdouble-promotion
        -Wformat=2
        -Wnull-dereference
        -Wswitch-default
        -Wsign-compare
        -Wcast-qual
        -Wwrite-strings
        -Wredundant-decls
        -Wpointer-arith
        -Wfloat-equal
        -Wvla
        -Werror=return-type
        # C-only flags isolated so C++ upper-layer targets can safely link project_warnings
        $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes>
        $<$<COMPILE_LANGUAGE:C>:-Wmissing-prototypes>
        $<$<COMPILE_LANGUAGE:C>:-Wnested-externs>
        $<$<COMPILE_LANGUAGE:C>:-Werror=implicit-function-declaration>
    )
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        target_compile_options(project_warnings INTERFACE
            -Wcast-align=strict
            -Wlogical-op
            -Wduplicated-cond
            -fstack-usage
        )
        if(NOT DEFINED KEEL_SANITIZER OR KEEL_SANITIZER STREQUAL "none")
            if(NOT "${KEEL_STACK_USAGE_LIMIT}" STREQUAL "")
                target_compile_options(project_warnings INTERFACE
                    "-Wstack-usage=${KEEL_STACK_USAGE_LIMIT}"
                )
            else()
                target_compile_options(project_warnings INTERFACE
                    $<$<CONFIG:Debug>:-Wstack-usage=640>
                    $<$<NOT:$<CONFIG:Debug>>:-Wstack-usage=320>
                )
            endif()
        endif()
    elseif(CMAKE_C_COMPILER_ID MATCHES "Clang")
        target_compile_options(project_warnings INTERFACE
            -Wcast-align
        )
    endif()
    if(ENABLE_WERROR)
        target_compile_options(project_warnings INTERFACE -Werror)
    endif()
elseif(MSVC)
    target_compile_options(project_warnings INTERFACE /W4)
    if(ENABLE_WERROR)
        target_compile_options(project_warnings INTERFACE /WX)
    endif()
endif()
