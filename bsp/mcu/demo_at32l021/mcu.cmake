if(NOT DEFINED KEEL_MCU_PART OR "${KEEL_MCU_PART}" STREQUAL "")
    set(KEEL_MCU_PART "AT32L021C8T7")
endif()

# Pure CPU ISA/ABI/section flags (zero vendor/SDK/RTOS macros).
if(NOT TARGET keel_arch_flags)
    add_library(keel_arch_flags INTERFACE)
    target_compile_options(keel_arch_flags INTERFACE
        -mcpu=cortex-m0plus
        -mthumb
        -ffunction-sections
        -fdata-sections
        -g3
    )
    target_link_options(keel_arch_flags INTERFACE
        -mcpu=cortex-m0plus
        -mthumb
        --specs=nano.specs
        -Wl,--gc-sections
        -Wl,--fatal-warnings
        -Wl,--print-memory-usage
        -Wl,--build-id=sha1
        -Wl,--wrap=SystemInit
    )
    target_link_libraries(keel_arch_flags INTERFACE keel_repro_flags)
endif()

set(AT32L021_SDK_DIR "${CMAKE_SOURCE_DIR}/third_party/at32l021_sdk")
set(AT32L021_CMSIS_DIR "${AT32L021_SDK_DIR}/libraries/cmsis/cm0plus")
set(AT32L021_DRV_DIR "${AT32L021_SDK_DIR}/libraries/drivers")

add_library(at32l021_sdk STATIC
    ${AT32L021_CMSIS_DIR}/device_support/system_at32l021.c
    ${AT32L021_DRV_DIR}/src/at32l021_crm.c
    ${AT32L021_DRV_DIR}/src/at32l021_flash.c
    ${AT32L021_DRV_DIR}/src/at32l021_gpio.c
    ${AT32L021_DRV_DIR}/src/at32l021_misc.c
    ${AT32L021_DRV_DIR}/src/at32l021_pwc.c
    ${AT32L021_DRV_DIR}/src/at32l021_usart.c
    ${AT32L021_DRV_DIR}/src/at32l021_wdt.c
)

target_compile_definitions(at32l021_sdk
    PUBLIC
        ${KEEL_MCU_PART}
        USE_STDPERIPH_DRIVER
)

target_include_directories(at32l021_sdk
    SYSTEM PUBLIC
        ${AT32L021_CMSIS_DIR}/core_support
        ${AT32L021_CMSIS_DIR}/device_support
        ${AT32L021_DRV_DIR}/inc
)

# Board provides at32l021_conf.h in cfg/sdk/ (never expose full BOARD_DIR)
if(DEFINED BOARD_DIR AND EXISTS "${BOARD_DIR}/cfg/sdk")
    target_include_directories(at32l021_sdk
        PUBLIC
            ${BOARD_DIR}/cfg/sdk
    )
endif()

target_compile_options(at32l021_sdk PRIVATE -w)
target_link_libraries(at32l021_sdk PRIVATE keel_arch_flags)

include("${CMAKE_SOURCE_DIR}/bsp/mcu/common/cortex_m.cmake")

add_library(keel_mcu OBJECT
    ${CMAKE_CURRENT_LIST_DIR}/clock.c
    ${CMAKE_CURRENT_LIST_DIR}/uart.c
    ${CMAKE_CURRENT_LIST_DIR}/backup_token.c
    ${AT32L021_CMSIS_DIR}/device_support/startup/gcc/startup_at32l021.s
)

keel_mcu_add_cortex_m(CMSIS_HEADER "at32l021.h")

target_include_directories(keel_mcu
    PUBLIC
        ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(keel_mcu
    PUBLIC
        at32l021_sdk
        keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
)
