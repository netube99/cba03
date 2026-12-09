keel_board_setup_rev("1_0")
keel_memory_map_resolve()

set(KEEL_MCU_PART "N32H473")
include("${CMAKE_SOURCE_DIR}/bsp/mcu/n32h473/mcu.cmake")
include("${CMAKE_SOURCE_DIR}/bsp/mcu/common/newlib_noheap.cmake")

keel_board_setup_diag()

set(BOARD_MAIN_SRC "${BOARD_DIR}/main.c")
set(BOARD_LINKER_SCRIPT "${BOARD_DIR}/cba03_n32h473ce.ld")

# Compose keel_board from always-on board_core.c plus ONLY the domain modules declared
# by the active target's KEEL_BOARD_MODULES.
set(BOARD_SRCS "${BOARD_DIR}/board_core.c")
if(DEFINED KEEL_BOARD_MODULES)
    foreach(_mod IN LISTS KEEL_BOARD_MODULES)
        if(_mod STREQUAL "diag")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_diag.c")
        elseif(_mod STREQUAL "stage_default")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_stage_default.c")
        elseif(_mod STREQUAL "can")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_can.c")
        elseif(_mod STREQUAL "motor")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_motor.c")
        else()
            message(FATAL_ERROR "Unknown KEEL_BOARD_MODULES entry '${_mod}' for board '${BOARD}'")
        endif()
    endforeach()
endif()

# OBJECT library guarantees ISR vector overrides always bind over startup stubs.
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
    )

    keel_configure_firmware_artifacts(${TARGET_NAME})

    find_program(PYOCD_EXECUTABLE pyocd HINTS "$ENV{HOME}/.local/bin")
    set(N32H47X_PACK "${CMAKE_SOURCE_DIR}/third_party/packs/NSING.N32H47x_DFP.1.0.1.pack")
    set(PYOCD_PROBE_UID "" CACHE STRING "Optional CMSIS-DAP probe unique ID")
    set(PYOCD_FREQ "250k" CACHE STRING "SWD clock frequency passed to pyOCD (250k recommended for CBA03)")
    set(PYOCD_EXTRA_ARGS "-M halt -O reset_type=sw_sysresetreq" CACHE STRING "Extra pyOCD flash flags")
    if(PYOCD_EXECUTABLE AND EXISTS "${N32H47X_PACK}")
        set(PYOCD_CMD_ARGS "")
        if(NOT "${PYOCD_PROBE_UID}" STREQUAL "")
            list(APPEND PYOCD_CMD_ARGS -u "${PYOCD_PROBE_UID}")
        endif()
        if(NOT "${PYOCD_FREQ}" STREQUAL "")
            list(APPEND PYOCD_CMD_ARGS -f "${PYOCD_FREQ}")
        endif()
        if(NOT KEEL_ACTIVE_SLOT STREQUAL "standalone"
           AND NOT "${PYOCD_EXTRA_ARGS}" MATCHES "(^| )-e( |$)|--erase")
            list(APPEND PYOCD_CMD_ARGS -e sector)
        elseif(NOT "${PYOCD_EXTRA_ARGS}" MATCHES "(^| )-e( |$)|--erase")
            list(APPEND PYOCD_CMD_ARGS -e sector)
        endif()
        if(NOT "${PYOCD_EXTRA_ARGS}" STREQUAL "")
            separate_arguments(PYOCD_EXTRA_LIST UNIX_COMMAND "${PYOCD_EXTRA_ARGS}")
            list(APPEND PYOCD_CMD_ARGS ${PYOCD_EXTRA_LIST})
        endif()
        add_custom_target(flash
            COMMAND "${PYOCD_EXECUTABLE}" flash
                    --pack "${N32H47X_PACK}"
                    -t n32h473ce
                    ${PYOCD_CMD_ARGS}
                    "$<TARGET_FILE:${TARGET_NAME}>"
            DEPENDS ${TARGET_NAME}
            USES_TERMINAL
            COMMENT "Flashing ${TARGET_NAME} (${KEEL_ACTIVE_SLOT}) to CBA03 (N32H473CE) via pyOCD"
        )
    endif()
endfunction()
