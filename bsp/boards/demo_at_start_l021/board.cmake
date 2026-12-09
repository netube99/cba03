keel_board_setup_rev("1_0")
keel_memory_map_resolve()

set(KEEL_MCU_PART "AT32L021C8T7")
include("${CMAKE_SOURCE_DIR}/bsp/mcu/demo_at32l021/mcu.cmake")
include("${CMAKE_SOURCE_DIR}/bsp/mcu/common/newlib_noheap.cmake")

keel_board_setup_rtos("ARM_CM0")
keel_board_setup_diag()

set(BOARD_MAIN_SRC "${BOARD_DIR}/main.c")
set(BOARD_LINKER_SCRIPT "${BOARD_DIR}/at32l021c8t7.ld")

# Compose keel_board from always-on board_core.c plus ONLY the domain modules declared
# by the active target's KEEL_BOARD_MODULES (prevents App peripheral ISRs leaking into Boot).
set(BOARD_SRCS "${BOARD_DIR}/board_core.c")
if(DEFINED KEEL_BOARD_MODULES)
    foreach(_mod IN LISTS KEEL_BOARD_MODULES)
        if(_mod STREQUAL "diag")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_diag.c")
        elseif(_mod STREQUAL "led")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_led.c")
        elseif(_mod STREQUAL "stage_default")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_stage_default.c")
        else()
            message(FATAL_ERROR "Unknown KEEL_BOARD_MODULES entry '${_mod}' for board '${BOARD}'")
        endif()
    endforeach()
endif()

# OBJECT library guarantees board-level hooks and ISR overrides bind cleanly.
add_library(keel_board OBJECT
    ${BOARD_SRCS}
)

target_compile_definitions(keel_board
    PRIVATE
        BOARD_DIAG_USE_UART=${BOARD_DIAG_USE_UART}
        BOARD_DIAG_USE_RTT=${BOARD_DIAG_USE_RTT}
)

target_include_directories(keel_board
    PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR}/generated
        ${BOARD_DIR}
)

target_link_libraries(keel_board
    PUBLIC
        keel_mcu
        keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
        ${BOARD_DIAG_LIBS}
        ${BOARD_RTOS_LIBS}
)
if(KEEL_TARGET_USE_DRIVERS)
    target_link_libraries(keel_board PUBLIC keel_drivers)
endif()

function(keel_board_configure_executable TARGET_NAME)
    target_include_directories(${TARGET_NAME}
        PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated
    )

    target_link_options(${TARGET_NAME}
        PRIVATE
            "-L${CMAKE_CURRENT_BINARY_DIR}/generated"
            "-L${CMAKE_SOURCE_DIR}/bsp/mcu/common"
            "-T${BOARD_LINKER_SCRIPT}"
    )

    set_target_properties(${TARGET_NAME} PROPERTIES
        LINK_DEPENDS "${BOARD_LINKER_SCRIPT};${KEEL_MEMORY_REGIONS_LD};${CMAKE_SOURCE_DIR}/bsp/mcu/common/keel_cortex_m_sections.ld"
    )

    target_link_libraries(${TARGET_NAME}
        PRIVATE
            project_warnings
            keel_arch_flags
            keel_board
            keel_mcu
            keel_newlib_noheap
            ${BOARD_DIAG_LIBS}
            ${BOARD_RTOS_LIBS}
    )

    keel_configure_firmware_artifacts(${TARGET_NAME})

    find_program(PYOCD_EXECUTABLE pyocd HINTS "$ENV{HOME}/.local/bin")
    set(AT32L021_PACK "${CMAKE_SOURCE_DIR}/third_party/packs/ArteryTek.AT32L021_DFP.2.0.9.pack")
    set(PYOCD_PROBE_UID "" CACHE STRING "Optional CMSIS-DAP probe unique ID")
    set(PYOCD_FREQ "1000k" CACHE STRING "SWD clock frequency passed to pyOCD (e.g. 250k, 1000k)")
    set(PYOCD_EXTRA_ARGS "" CACHE STRING "Optional extra pyOCD flash flags (e.g. -M halt -e sector)")
    if(PYOCD_EXECUTABLE AND EXISTS "${AT32L021_PACK}")
        set(PYOCD_CMD_ARGS "")
        if(NOT "${PYOCD_PROBE_UID}" STREQUAL "")
            list(APPEND PYOCD_CMD_ARGS -u "${PYOCD_PROBE_UID}")
        endif()
        if(NOT "${PYOCD_FREQ}" STREQUAL "")
            list(APPEND PYOCD_CMD_ARGS -f "${PYOCD_FREQ}")
        endif()
        # In multi-firmware slot builds, default to sector erase so flashing app never wipes boot.
        if(NOT KEEL_ACTIVE_SLOT STREQUAL "standalone"
           AND NOT "${PYOCD_EXTRA_ARGS}" MATCHES "(^| )-e( |$)|--erase")
            list(APPEND PYOCD_CMD_ARGS -e sector)
        endif()
        if(NOT "${PYOCD_EXTRA_ARGS}" STREQUAL "")
            separate_arguments(PYOCD_EXTRA_LIST UNIX_COMMAND "${PYOCD_EXTRA_ARGS}")
            list(APPEND PYOCD_CMD_ARGS ${PYOCD_EXTRA_LIST})
        endif()
        add_custom_target(flash
            COMMAND "${PYOCD_EXECUTABLE}" flash
                    --pack "${AT32L021_PACK}"
                    -t at32l021c8t7
                    ${PYOCD_CMD_ARGS}
                    "$<TARGET_FILE:${TARGET_NAME}>"
            DEPENDS ${TARGET_NAME}
            USES_TERMINAL
            COMMENT "Flashing ${TARGET_NAME} (${KEEL_ACTIVE_SLOT}) to AT32L021C8T7 via pyOCD CMSIS-DAP"
        )
    endif()
endfunction()
