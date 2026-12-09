set(FREERTOS_SRC_DIR "${CMAKE_SOURCE_DIR}/third_party/freertos_kernel")

if(NOT EXISTS "${FREERTOS_SRC_DIR}/tasks.c")
    message(FATAL_ERROR "FreeRTOS-Kernel not found at ${FREERTOS_SRC_DIR}")
endif()

if(NOT DEFINED FREERTOS_PORT_LIBS)
    set(FREERTOS_PORT_LIBS "")
endif()

# Allow custom port overrides (e.g., ARM_CM7, RISC-V, SMP) via KEEL_FREERTOS_PORT_SRCS / KEEL_FREERTOS_PORT_INC
if(DEFINED KEEL_FREERTOS_PORT_SRCS AND DEFINED KEEL_FREERTOS_PORT_INC)
    set(FREERTOS_PORT_SRCS ${KEEL_FREERTOS_PORT_SRCS})
    set(FREERTOS_PORT_INC ${KEEL_FREERTOS_PORT_INC})
    if(NOT DEFINED KEEL_FREERTOS_PORT_DEF)
        set(FREERTOS_PORT_DEF KEEL_FREERTOS_PORT_CUSTOM=1)
    else()
        set(FREERTOS_PORT_DEF "${KEEL_FREERTOS_PORT_DEF}")
    endif()
elseif(KEEL_FREERTOS_PORT STREQUAL "ARM_CM0")
    set(FREERTOS_PORT_SRCS
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM0/port.c
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM0/portasm.c
    )
    set(FREERTOS_PORT_INC
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM0
    )
    set(FREERTOS_PORT_DEF KEEL_FREERTOS_PORT_ARM_CM0=1)
elseif(KEEL_FREERTOS_PORT STREQUAL "ARM_CM3")
    set(FREERTOS_PORT_SRCS
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM3/port.c
    )
    set(FREERTOS_PORT_INC
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM3
    )
    set(FREERTOS_PORT_DEF KEEL_FREERTOS_PORT_ARM_CM3=1)
elseif(KEEL_FREERTOS_PORT STREQUAL "ARM_CM4F")
    set(FREERTOS_PORT_SRCS
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM4F/port.c
    )
    set(FREERTOS_PORT_INC
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM4F
    )
    set(FREERTOS_PORT_DEF KEEL_FREERTOS_PORT_ARM_CM4F=1)
elseif(KEEL_FREERTOS_PORT STREQUAL "ARM_CM7")
    set(FREERTOS_PORT_SRCS
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM7/r0p1/port.c
    )
    set(FREERTOS_PORT_INC
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM7/r0p1
    )
    set(FREERTOS_PORT_DEF KEEL_FREERTOS_PORT_ARM_CM7=1)
elseif(KEEL_FREERTOS_PORT STREQUAL "ARM_CM33_NTZ")
    set(FREERTOS_PORT_SRCS
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM33_NTZ/non_secure/port.c
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM33_NTZ/non_secure/portasm.c
    )
    set(FREERTOS_PORT_INC
        ${FREERTOS_SRC_DIR}/portable/GCC/ARM_CM33_NTZ/non_secure
    )
    set(FREERTOS_PORT_DEF KEEL_FREERTOS_PORT_ARM_CM33_NTZ=1)
elseif(KEEL_FREERTOS_PORT STREQUAL "RISC_V")
    set(FREERTOS_PORT_SRCS
        ${FREERTOS_SRC_DIR}/portable/GCC/RISC-V/port.c
        ${FREERTOS_SRC_DIR}/portable/GCC/RISC-V/portASM.S
    )
    set(FREERTOS_PORT_INC
        ${FREERTOS_SRC_DIR}/portable/GCC/RISC-V
    )
    set(FREERTOS_PORT_DEF KEEL_FREERTOS_PORT_RISCV=1)
elseif(KEEL_FREERTOS_PORT STREQUAL "POSIX")
    set(FREERTOS_PORT_SRCS
        ${FREERTOS_SRC_DIR}/portable/ThirdParty/GCC/Posix/port.c
        ${FREERTOS_SRC_DIR}/portable/ThirdParty/GCC/Posix/utils/wait_for_event.c
    )
    set(FREERTOS_PORT_INC
        ${FREERTOS_SRC_DIR}/portable/ThirdParty/GCC/Posix
        ${FREERTOS_SRC_DIR}/portable/ThirdParty/GCC/Posix/utils
    )
    set(FREERTOS_PORT_LIBS pthread)
    set(FREERTOS_PORT_DEF KEEL_FREERTOS_PORT_POSIX=1)
else()
    message(FATAL_ERROR
        "Unsupported KEEL_FREERTOS_PORT='${KEEL_FREERTOS_PORT}'. "
        "Use a built-in port or define KEEL_FREERTOS_PORT_SRCS & KEEL_FREERTOS_PORT_INC."
    )
endif()

add_library(freertos_kernel STATIC
    ${FREERTOS_SRC_DIR}/event_groups.c
    ${FREERTOS_SRC_DIR}/list.c
    ${FREERTOS_SRC_DIR}/queue.c
    ${FREERTOS_SRC_DIR}/stream_buffer.c
    ${FREERTOS_SRC_DIR}/tasks.c
    ${FREERTOS_SRC_DIR}/timers.c
    ${FREERTOS_PORT_SRCS}
)

# Target-scoped RTOS macros (NEVER global add_compile_definitions — Zone A stays isolated)
target_compile_definitions(freertos_kernel
    PUBLIC
        KEEL_USE_FREERTOS=1
        ${FREERTOS_PORT_DEF}
)

target_include_directories(freertos_kernel
    SYSTEM PUBLIC
        ${FREERTOS_SRC_DIR}/include
        ${FREERTOS_PORT_INC}
    PUBLIC
        ${CMAKE_CURRENT_LIST_DIR}
)

# Expose ONLY board cfg/freertos/ so callers see freertos_port_cfg.h without leaking BOARD_DIR
if(DEFINED BOARD_DIR AND EXISTS "${BOARD_DIR}/cfg/freertos")
    target_include_directories(freertos_kernel PUBLIC ${BOARD_DIR}/cfg/freertos)
endif()

target_link_libraries(freertos_kernel
    PUBLIC
        ${FREERTOS_PORT_LIBS}
        keel_core
    PRIVATE
        keel_arch_flags
)

target_compile_options(freertos_kernel PRIVATE -w)
if(KEEL_FREERTOS_PORT STREQUAL "POSIX")
    target_compile_definitions(freertos_kernel PRIVATE _GNU_SOURCE)
endif()

add_library(keel_rtos OBJECT
    ${CMAKE_CURRENT_LIST_DIR}/osal_freertos.c
)

target_link_libraries(keel_rtos
    PUBLIC
        freertos_kernel
        keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
)
