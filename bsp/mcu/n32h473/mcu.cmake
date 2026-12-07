if(NOT DEFINED KEEL_MCU_PART OR "${KEEL_MCU_PART}" STREQUAL "")
    set(KEEL_MCU_PART "N32H473")
endif()

# Pure CPU ISA/ABI/section flags (zero vendor/SDK/RTOS macros).
if(NOT TARGET keel_arch_flags)
    add_library(keel_arch_flags INTERFACE)
    target_compile_options(keel_arch_flags INTERFACE
        -mcpu=cortex-m4
        -mthumb
        -mfpu=fpv4-sp-d16
        -mfloat-abi=hard
        -fno-math-errno
        -ffunction-sections
        -fdata-sections
        -g3
    )
    target_link_options(keel_arch_flags INTERFACE
        -mcpu=cortex-m4
        -mthumb
        -mfpu=fpv4-sp-d16
        -mfloat-abi=hard
        --specs=nano.specs
        -Wl,--gc-sections
        -Wl,--fatal-warnings
        -Wl,--print-memory-usage
        -Wl,--build-id=sha1
    )
    target_link_libraries(keel_arch_flags INTERFACE keel_repro_flags)
endif()

set(N32H473_SDK_DIR "${CMAKE_SOURCE_DIR}/third_party/n32h47x_48x_sdk/firmware")
set(N32H473_CMSIS_DIR "${N32H473_SDK_DIR}/CMSIS")
set(N32H473_DRV_DIR "${N32H473_SDK_DIR}/n32h47x_48x_std_periph_driver")

add_library(n32h473_sdk STATIC
    ${N32H473_CMSIS_DIR}/device/system_n32h47x_48x.c
    ${N32H473_DRV_DIR}/src/misc.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_adc.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_dma.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_fdcan.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_flash.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_gpio.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_iwdg.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_pga.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_pwr.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_rcc.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_spi.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_tim.c
    ${N32H473_DRV_DIR}/src/n32h47x_48x_usart.c
)

target_compile_definitions(n32h473_sdk
    PUBLIC
        ${KEEL_MCU_PART}
        USE_STDPERIPH_DRIVER
        HSE_VALUE=24000000
        VECT_TAB_OFFSET=0x0
)

target_include_directories(n32h473_sdk
    SYSTEM PUBLIC
        ${N32H473_CMSIS_DIR}/core
        ${N32H473_CMSIS_DIR}/device
        ${N32H473_DRV_DIR}/inc
)

if(DEFINED BOARD_DIR AND EXISTS "${BOARD_DIR}/cfg/sdk")
    target_include_directories(n32h473_sdk
        PUBLIC
            ${BOARD_DIR}/cfg/sdk
    )
endif()

target_compile_options(n32h473_sdk PRIVATE -w)
target_link_libraries(n32h473_sdk PRIVATE keel_arch_flags)

add_library(keel_mcu OBJECT
    ${CMAKE_CURRENT_LIST_DIR}/clock.c
    ${CMAKE_CURRENT_LIST_DIR}/uart.c
    ${N32H473_CMSIS_DIR}/device/startup/startup_n32h473_gcc.s
)

include("${CMAKE_SOURCE_DIR}/bsp/mcu/common/cortex_m.cmake")
keel_mcu_add_cortex_m(TARGET keel_mcu CMSIS_HEADER "n32h47x_48x.h")

target_include_directories(keel_mcu
    PUBLIC
        ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(keel_mcu
    PUBLIC
        n32h473_sdk
        keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
)
