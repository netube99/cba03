# Shared board-level CMake helpers to avoid boilerplate duplication across boards.

macro(keel_board_setup_rev DEFAULT_REV)
    if(NOT DEFINED BOARD_REV OR "${BOARD_REV}" STREQUAL "")
        set(BOARD_REV "${DEFAULT_REV}")
    endif()

    set(BOARD_DIR "${CMAKE_CURRENT_LIST_DIR}")
    set(BOARD_REV_HEADER "${BOARD_DIR}/revs/rev_${BOARD_REV}.h")
    if(NOT EXISTS "${BOARD_REV_HEADER}")
        message(FATAL_ERROR "Board revision header not found: ${BOARD_REV_HEADER}")
    endif()

    configure_file(
        "${BOARD_REV_HEADER}"
        "${CMAKE_CURRENT_BINARY_DIR}/generated/board_rev_cfg.h"
        COPYONLY
    )
endmacro()

macro(keel_board_setup_rtos PORT_NAME)
    set(BOARD_RTOS_LIBS "")
    if(KEEL_OSAL_BACKEND STREQUAL "freertos")
        set(KEEL_FREERTOS_PORT "${PORT_NAME}")
        include("${CMAKE_SOURCE_DIR}/bsp/rtos/freertos/freertos.cmake")
        set(BOARD_RTOS_LIBS keel_rtos)
        if(TARGET keel_mcu)
            target_compile_definitions(keel_mcu PRIVATE KEEL_USE_FREERTOS=1)
        endif()
    endif()
endmacro()

macro(keel_board_setup_diag)
    set(BOARD_DIAG_LIBS "")
    set(BOARD_DIAG_USE_UART 0)
    set(BOARD_DIAG_USE_RTT 0)
    if(KEEL_DIAG_BACKEND STREQUAL "uart" OR KEEL_DIAG_BACKEND STREQUAL "both")
        set(BOARD_DIAG_USE_UART 1)
    endif()
    if(KEEL_DIAG_BACKEND STREQUAL "rtt" OR KEEL_DIAG_BACKEND STREQUAL "both")
        include("${CMAKE_SOURCE_DIR}/bsp/mcu/common/segger_rtt.cmake")
        set(BOARD_DIAG_LIBS keel_segger_rtt)
        set(BOARD_DIAG_USE_RTT 1)
    endif()
endmacro()
