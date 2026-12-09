set(KEEL_CORTEX_M_COMMON_DIR "${CMAKE_CURRENT_LIST_DIR}")

# Attach shared Cortex-M OSAL, 1 ms SysTick, fixed-RAM fault persistence,
# and Boot -> App jump trampoline to an MCU OBJECT library (default: keel_mcu).
function(keel_mcu_add_cortex_m)
    cmake_parse_arguments(ARG "" "TARGET;CMSIS_HEADER" "" ${ARGN})
    if(NOT ARG_TARGET)
        set(ARG_TARGET "keel_mcu")
    endif()
    if(NOT ARG_CMSIS_HEADER)
        message(FATAL_ERROR "keel_mcu_add_cortex_m() requires CMSIS_HEADER")
    endif()

    target_sources(${ARG_TARGET}
        PRIVATE
            "${KEEL_CORTEX_M_COMMON_DIR}/cortex_m_osal.c"
            "${KEEL_CORTEX_M_COMMON_DIR}/cortex_m_systick.c"
            "${KEEL_CORTEX_M_COMMON_DIR}/cortex_m_fault.c"
            "${KEEL_CORTEX_M_COMMON_DIR}/cortex_m_jump.c"
    )

    target_include_directories(${ARG_TARGET}
        PUBLIC
            "${KEEL_CORTEX_M_COMMON_DIR}"
    )

    target_compile_definitions(${ARG_TARGET}
        PRIVATE
            "KEEL_CMSIS_HEADER=\"${ARG_CMSIS_HEADER}\""
    )
endfunction()
