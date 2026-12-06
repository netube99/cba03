cmake_minimum_required(VERSION 3.21)

set(BOARD "host_sim" CACHE STRING "Target board name under bsp/boards/")
set(BOARD_REV "" CACHE STRING "Target PCB revision (e.g. 1_0)")
set(KEEL_IMAGE "app" CACHE STRING "Target firmware image role: app, boot, or recovery")
set(KEEL_OSAL_BACKEND "baremetal" CACHE STRING "OSAL backend: baremetal or freertos")
set(KEEL_DIAG_BACKEND "uart" CACHE STRING "Embedded diagnostic log backend: uart, rtt, or both")
set(KEEL_SANITIZER "none" CACHE STRING "Host sanitizer mode: none or asan")

if(NOT KEEL_SANITIZER STREQUAL "none" AND NOT KEEL_SANITIZER STREQUAL "asan")
    message(FATAL_ERROR "Unsupported KEEL_SANITIZER='${KEEL_SANITIZER}'. Expected 'none' or 'asan'.")
endif()

if(NOT KEEL_OSAL_BACKEND STREQUAL "baremetal" AND NOT KEEL_OSAL_BACKEND STREQUAL "freertos")
    message(FATAL_ERROR "Unsupported KEEL_OSAL_BACKEND='${KEEL_OSAL_BACKEND}'. Expected 'baremetal' or 'freertos'.")
endif()

if(NOT KEEL_DIAG_BACKEND STREQUAL "uart"
   AND NOT KEEL_DIAG_BACKEND STREQUAL "rtt"
   AND NOT KEEL_DIAG_BACKEND STREQUAL "both")
    message(FATAL_ERROR "Unsupported KEEL_DIAG_BACKEND='${KEEL_DIAG_BACKEND}'. Expected 'uart', 'rtt', or 'both'.")
endif()

if(NOT KEEL_IMAGE STREQUAL "app"
   AND NOT KEEL_IMAGE STREQUAL "boot"
   AND NOT KEEL_IMAGE STREQUAL "recovery")
    message(FATAL_ERROR "Unsupported KEEL_IMAGE='${KEEL_IMAGE}'. Expected 'app', 'boot', or 'recovery'.")
endif()

project(cba03_foc VERSION 0.1.0 LANGUAGES C ASM)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(BOARD_CMAKE "${CMAKE_SOURCE_DIR}/bsp/boards/${BOARD}/board.cmake")
if(NOT EXISTS "${BOARD_CMAKE}")
    message(FATAL_ERROR "Unknown BOARD='${BOARD}'. Expected ${BOARD_CMAKE}")
endif()

include("${CMAKE_SOURCE_DIR}/cmake/warnings.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/keel_board_helpers.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/firmware_artifacts.cmake")

# Board defines keel_arch_flags, keel_mcu, keel_board, optional RTOS/diag libs,
# BOARD_MAIN_SRC, and keel_board_configure_executable() — never hardcodes executables.
include("${BOARD_CMAKE}")
include("${CMAKE_SOURCE_DIR}/cmake/fw_meta.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/osal_cfg.cmake")

if(BOARD STREQUAL "host_sim" AND TARGET keel_arch_flags AND KEEL_SANITIZER STREQUAL "asan")
    target_compile_options(keel_arch_flags INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(keel_arch_flags INTERFACE -fsanitize=address,undefined)
endif()

set(KEEL_CORE_SRCS
    core/assert.c
    core/fw_info.c
    core/log.c
    core/ringbuf.c
)
if(KEEL_OSAL_BACKEND STREQUAL "baremetal")
    list(APPEND KEEL_CORE_SRCS core/osal.c)
endif()

# Zone A (OS-agnostic): core, drivers, portable middleware never link freertos_kernel or vendor SDKs
add_library(keel_core STATIC
    ${KEEL_CORE_SRCS}
)
add_dependencies(keel_core fw_meta_update)
target_include_directories(keel_core
    PUBLIC
        ${CMAKE_SOURCE_DIR}
        ${FW_META_GEN_DIR}
        ${KEEL_OSAL_CFG_DIR}
)
target_link_libraries(keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(keel_core PRIVATE -Wsign-conversion)
endif()

add_library(keel_drivers STATIC
    drivers/led.c
    drivers/kth7823.c
)
target_link_libraries(keel_drivers
    PUBLIC
        keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
)

add_library(keel_middleware STATIC
    middleware/kv.c
    middleware/foc_math.c
    middleware/foc_ctrl.c
    middleware/can_proto.c
)
target_link_libraries(keel_middleware
    PUBLIC
        keel_drivers
        keel_core
        m
    PRIVATE
        keel_arch_flags
        project_warnings
)

# Zone B (app): in FreeRTOS builds, app/ may call native FreeRTOS APIs directly
if(KEEL_OSAL_BACKEND STREQUAL "freertos" AND EXISTS "${CMAKE_SOURCE_DIR}/app/app_freertos.c")
    set(KEEL_APP_SRCS
        app/app_common.c
        app/app_freertos.c
    )
else()
    set(KEEL_APP_SRCS
        app/app_common.c
        app/app.c
    )
endif()

add_library(keel_app STATIC
    ${KEEL_APP_SRCS}
)
target_link_libraries(keel_app
    PUBLIC
        keel_middleware
        keel_drivers
        keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
)
if(KEEL_OSAL_BACKEND STREQUAL "freertos" AND TARGET freertos_kernel)
    target_link_libraries(keel_app
        PRIVATE
            freertos_kernel
    )
endif()

# Primary firmware image (multi-image projects can declare additional executables
# such as bootloader/recovery and call keel_board_configure_executable() on each)
add_executable(firmware
    ${BOARD_MAIN_SRC}
)
target_link_libraries(firmware
    PRIVATE
        keel_app
        keel_middleware
        keel_drivers
        keel_core
)
keel_board_configure_executable(firmware IMAGE_NAME "${KEEL_IMAGE}")

if(BOARD STREQUAL "host_sim")
    enable_testing()
    add_subdirectory(tests)
endif()
