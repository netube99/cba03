keel_board_setup_rev("1_0")
keel_memory_map_resolve()

include("${CMAKE_SOURCE_DIR}/bsp/mcu/host/mcu.cmake")
keel_board_setup_rtos("POSIX")

set(BOARD_MAIN_SRC "${BOARD_DIR}/main.c")

set(BOARD_SRCS "${BOARD_DIR}/board_core.c")
if(DEFINED KEEL_BOARD_MODULES)
    foreach(_mod IN LISTS KEEL_BOARD_MODULES)
        if(_mod STREQUAL "diag")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_diag.c")
        elseif(_mod STREQUAL "led")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_led.c")
        elseif(_mod STREQUAL "stage_default")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_stage_default.c")
        elseif(_mod STREQUAL "motor")
            list(APPEND BOARD_SRCS "${BOARD_DIR}/bsp_motor_stub.c")
        elseif(_mod STREQUAL "can")
            # bsp_motor_stub.c provides host CAN & motor stubs
        else()
            message(FATAL_ERROR "Unknown KEEL_BOARD_MODULES entry '${_mod}' for board '${BOARD}'")
        endif()
    endforeach()
endif()

add_library(keel_board OBJECT
    ${BOARD_SRCS}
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
        ${BOARD_RTOS_LIBS}
)
if(KEEL_TARGET_USE_DRIVERS)
    target_link_libraries(keel_board PUBLIC keel_drivers)
endif()

function(keel_board_configure_executable TARGET_NAME)
    set_target_properties(${TARGET_NAME} PROPERTIES
        OUTPUT_NAME "host_sim_rev${BOARD_REV}_${KEEL_TARGET}"
    )

    target_include_directories(${TARGET_NAME}
        PRIVATE
            ${CMAKE_CURRENT_BINARY_DIR}/generated
    )

    target_link_libraries(${TARGET_NAME}
        PRIVATE
            project_warnings
            keel_arch_flags
            keel_board
            keel_mcu
            ${BOARD_RTOS_LIBS}
    )
endfunction()
