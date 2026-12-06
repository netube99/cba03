keel_board_setup_rev("1_0")

set(KEEL_MCU_PART "N32H473")
include("${CMAKE_SOURCE_DIR}/bsp/mcu/n32h473/mcu.cmake")
include("${CMAKE_SOURCE_DIR}/bsp/mcu/common/newlib_noheap.cmake")

keel_board_setup_diag()

set(BOARD_MAIN_SRC "${BOARD_DIR}/main.c")
set(BOARD_DEFAULT_LINKER_SCRIPT "${BOARD_DIR}/cba03_n32h473ce.ld")

# OBJECT library guarantees ISR vector overrides (irq.c) always bind over startup stubs.
add_library(keel_board OBJECT
    ${BOARD_DIR}/board_init.c
    ${BOARD_DIR}/irq.c
    ${BOARD_DIR}/bsp_can.c
    ${BOARD_DIR}/bsp_motor.c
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
        keel_drivers
    PRIVATE
        keel_arch_flags
        project_warnings
        ${BOARD_DIAG_LIBS}
)

function(keel_board_configure_executable TARGET_NAME)
    cmake_parse_arguments(ARG "" "IMAGE_NAME;LINKER_SCRIPT" "" ${ARGN})
    if(NOT ARG_IMAGE_NAME)
        set(ARG_IMAGE_NAME "app")
    endif()
    if(NOT ARG_LINKER_SCRIPT)
        set(ARG_LINKER_SCRIPT "${BOARD_DEFAULT_LINKER_SCRIPT}")
    endif()

    target_include_directories(${TARGET_NAME}
        PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated
    )

    target_link_options(${TARGET_NAME}
        PRIVATE
            "-T${ARG_LINKER_SCRIPT}"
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

    keel_configure_firmware_artifacts(${TARGET_NAME}
        IMAGE_NAME "${ARG_IMAGE_NAME}"
    )

    if(TARGET_NAME STREQUAL "firmware")
        find_program(PYOCD_EXECUTABLE pyocd HINTS "$ENV{HOME}/.local/bin")
        set(N32H47X_PACK "${CMAKE_SOURCE_DIR}/third_party/packs/NSING.N32H47x_DFP.1.0.1.pack")
        if(PYOCD_EXECUTABLE AND EXISTS "${N32H47X_PACK}")
            add_custom_target(flash
                COMMAND "${PYOCD_EXECUTABLE}" flash
                        --pack "${N32H47X_PACK}"
                        -t n32h473ce
                        -f 250k
                        -M halt
                        -O reset_type=sw_sysresetreq
                        -e sector
                        "$<TARGET_FILE:${TARGET_NAME}>"
                DEPENDS ${TARGET_NAME}
                USES_TERMINAL
                COMMENT "Flashing ${TARGET_NAME} to CBA03 (N32H473CE) @ 250 kHz via pyOCD"
            )
        endif()
    endif()
endfunction()
