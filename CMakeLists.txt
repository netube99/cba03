cmake_minimum_required(VERSION 3.21)

set(BOARD "host_sim" CACHE STRING "Target board name under bsp/boards/")
set(BOARD_REV "" CACHE STRING "Target PCB revision (e.g. 1_0)")
set(KEEL_TARGET "" CACHE STRING "Firmware target under targets/ (auto-selected if omitted)")
set(KEEL_MEMORY_SLOT "" CACHE STRING "Flash slot override (empty=target default, or 'standalone')")
set(KEEL_OSAL_BACKEND "" CACHE STRING "OSAL backend override: empty(target default), baremetal, or freertos")
set(KEEL_DIAG_BACKEND "" CACHE STRING "Diagnostic backend override: empty(target default), uart, rtt, or both")
set(KEEL_SANITIZER "none" CACHE STRING "Host sanitizer mode: none or asan")

if(NOT KEEL_SANITIZER STREQUAL "none" AND NOT KEEL_SANITIZER STREQUAL "asan")
    message(FATAL_ERROR "Unsupported KEEL_SANITIZER='${KEEL_SANITIZER}'. Expected 'none' or 'asan'.")
endif()

project(cba03_foc VERSION 0.1.0 LANGUAGES C ASM)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Auto-resolve KEEL_TARGET cleanly for both single-firmware and multi-firmware repos.
if("${KEEL_TARGET}" STREQUAL "")
    file(GLOB _target_entries LIST_DIRECTORIES true "${CMAKE_SOURCE_DIR}/targets/*")
    set(_available_targets "")
    foreach(_entry IN LISTS _target_entries)
        if(IS_DIRECTORY "${_entry}" AND EXISTS "${_entry}/target.cmake")
            get_filename_component(_tname "${_entry}" NAME)
            list(APPEND _available_targets "${_tname}")
        endif()
    endforeach()
    list(LENGTH _available_targets _target_count)
    if(_target_count EQUAL 1)
        list(GET _available_targets 0 KEEL_TARGET)
    elseif(EXISTS "${CMAKE_SOURCE_DIR}/targets/app/target.cmake")
        set(KEEL_TARGET "app")
    else()
        message(FATAL_ERROR "Specify -DKEEL_TARGET=<name>. Available targets: ${_available_targets}")
    endif()
endif()

set(KEEL_TARGET_DIR "${CMAKE_SOURCE_DIR}/targets/${KEEL_TARGET}")
set(KEEL_TARGET_CMAKE "${KEEL_TARGET_DIR}/target.cmake")
if(NOT EXISTS "${KEEL_TARGET_CMAKE}")
    message(FATAL_ERROR "Unknown KEEL_TARGET='${KEEL_TARGET}'. Expected ${KEEL_TARGET_CMAKE}")
endif()

# Default target properties before including target.cmake
set(KEEL_TARGET_VERSION "")
set(KEEL_TARGET_FW_ID 0)
set(KEEL_TARGET_DEFAULT_SLOT "standalone")
set(KEEL_TARGET_DEFAULT_OSAL "baremetal")
set(KEEL_TARGET_ALLOWED_OSAL "baremetal" "freertos")
set(KEEL_TARGET_DEFAULT_DIAG "uart")
set(KEEL_TARGET_USE_DRIVERS ON)
set(KEEL_TARGET_USE_MIDDLEWARE ON)
set(KEEL_TARGET_MIN_STACK_SIZE 0x00000800)
set(KEEL_TARGET_STACK_LIMIT "")
set(KEEL_TARGET_LOG_LEVEL "")
set(KEEL_BOARD_MODULES "")
set(KEEL_TARGET_SRCS "")
set(KEEL_TARGET_SRCS_BAREMETAL "")
set(KEEL_TARGET_SRCS_FREERTOS "")

# Declarative single-pass target load (target.cmake must never be evaluated twice).
include("${KEEL_TARGET_CMAKE}")

if("${KEEL_OSAL_BACKEND}" STREQUAL "")
    set(KEEL_OSAL_BACKEND "${KEEL_TARGET_DEFAULT_OSAL}")
endif()
if("${KEEL_DIAG_BACKEND}" STREQUAL "")
    set(KEEL_DIAG_BACKEND "${KEEL_TARGET_DEFAULT_DIAG}")
endif()

if(NOT KEEL_OSAL_BACKEND STREQUAL "baremetal" AND NOT KEEL_OSAL_BACKEND STREQUAL "freertos")
    message(FATAL_ERROR "Unsupported KEEL_OSAL_BACKEND='${KEEL_OSAL_BACKEND}'. Expected 'baremetal' or 'freertos'.")
endif()
list(FIND KEEL_TARGET_ALLOWED_OSAL "${KEEL_OSAL_BACKEND}" _osal_ok)
if(_osal_ok EQUAL -1)
    message(FATAL_ERROR "Target '${KEEL_TARGET}' forbids KEEL_OSAL_BACKEND='${KEEL_OSAL_BACKEND}' (allowed: ${KEEL_TARGET_ALLOWED_OSAL}).")
endif()

if(NOT KEEL_DIAG_BACKEND STREQUAL "uart"
   AND NOT KEEL_DIAG_BACKEND STREQUAL "rtt"
   AND NOT KEEL_DIAG_BACKEND STREQUAL "both")
    message(FATAL_ERROR "Unsupported KEEL_DIAG_BACKEND='${KEEL_DIAG_BACKEND}'. Expected 'uart', 'rtt', or 'both'.")
endif()

if(KEEL_OSAL_BACKEND STREQUAL "freertos")
    list(APPEND KEEL_TARGET_SRCS ${KEEL_TARGET_SRCS_FREERTOS})
else()
    list(APPEND KEEL_TARGET_SRCS ${KEEL_TARGET_SRCS_BAREMETAL})
endif()

set(_keel_log_level_val "")
if(NOT "${KEEL_TARGET_LOG_LEVEL}" STREQUAL "")
    if(KEEL_TARGET_LOG_LEVEL STREQUAL "NONE")
        set(_keel_log_level_val "(-1)")
    elseif(KEEL_TARGET_LOG_LEVEL STREQUAL "ERROR")
        set(_keel_log_level_val 0)
    elseif(KEEL_TARGET_LOG_LEVEL STREQUAL "WARN")
        set(_keel_log_level_val 1)
    elseif(KEEL_TARGET_LOG_LEVEL STREQUAL "INFO")
        set(_keel_log_level_val 2)
    elseif(KEEL_TARGET_LOG_LEVEL STREQUAL "DEBUG")
        set(_keel_log_level_val 3)
    else()
        message(FATAL_ERROR "Unsupported KEEL_TARGET_LOG_LEVEL='${KEEL_TARGET_LOG_LEVEL}'. Expected NONE, ERROR, WARN, INFO, or DEBUG.")
    endif()
endif()

set(BOARD_CMAKE "${CMAKE_SOURCE_DIR}/bsp/boards/${BOARD}/board.cmake")
if(NOT EXISTS "${BOARD_CMAKE}")
    message(FATAL_ERROR "Unknown BOARD='${BOARD}'. Expected ${BOARD_CMAKE}")
endif()

include("${CMAKE_SOURCE_DIR}/cmake/warnings.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/keel_board_helpers.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/keel_memory_map.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/firmware_artifacts.cmake")

# Board resolves memory map, defines keel_arch_flags, keel_mcu, keel_board (composed from
# KEEL_BOARD_MODULES), optional RTOS/diag libs, BOARD_MAIN_SRC, and keel_board_configure_executable().
include("${BOARD_CMAKE}")
include("${CMAKE_SOURCE_DIR}/cmake/fw_meta.cmake")
include("${CMAKE_SOURCE_DIR}/cmake/osal_cfg.cmake")

if(BOARD STREQUAL "host_sim" AND TARGET keel_arch_flags AND KEEL_SANITIZER STREQUAL "asan")
    target_compile_options(keel_arch_flags INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(keel_arch_flags INTERFACE -fsanitize=address,undefined)
endif()

set(KEEL_CORE_SRCS
    core/assert.c
    core/boot_handoff.c
    core/crc32.c
    core/err.c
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

# Always build keel_drivers & keel_middleware when enabled by the target (or for host_sim unit tests)
if(KEEL_TARGET_USE_DRIVERS OR BOARD STREQUAL "host_sim")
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
endif()

if(KEEL_TARGET_USE_MIDDLEWARE OR BOARD STREQUAL "host_sim")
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
endif()

# Active firmware target library (replaces singleton keel_app)
add_library(keel_target STATIC
    ${KEEL_TARGET_SRCS}
)
target_link_libraries(keel_target
    PUBLIC
        keel_core
    PRIVATE
        keel_arch_flags
        project_warnings
)
if(KEEL_TARGET_USE_DRIVERS)
    target_link_libraries(keel_target PUBLIC keel_drivers)
endif()
if(KEEL_TARGET_USE_MIDDLEWARE)
    target_link_libraries(keel_target PUBLIC keel_middleware)
endif()
if(KEEL_OSAL_BACKEND STREQUAL "freertos" AND TARGET freertos_kernel)
    target_link_libraries(keel_target PRIVATE freertos_kernel)
endif()
if(NOT "${_keel_log_level_val}" STREQUAL "")
    target_compile_definitions(keel_target PRIVATE LOG_COMPILE_LEVEL=${_keel_log_level_val})
endif()
if(NOT "${KEEL_TARGET_STACK_LIMIT}" STREQUAL ""
   AND CMAKE_C_COMPILER_ID STREQUAL "GNU"
   AND KEEL_SANITIZER STREQUAL "none")
    target_compile_options(keel_target PRIVATE "-Wstack-usage=${KEEL_TARGET_STACK_LIMIT}")
endif()

# Firmware executable (keel_target transitively propagates keel_core/drivers/middleware)
add_executable(firmware
    ${BOARD_MAIN_SRC}
)
target_link_libraries(firmware
    PRIVATE
        keel_target
)
keel_board_configure_executable(firmware)

# Standalone fallback weak stubs for bsp_boot.h (built & linked only for standalone slot builds)
if(KEEL_ACTIVE_SLOT STREQUAL "standalone")
    add_library(keel_bsp_boot_weak STATIC
        bsp/bsp_boot_weak.c
    )
    target_link_libraries(keel_bsp_boot_weak
        PUBLIC
            keel_core
        PRIVATE
            keel_arch_flags
            project_warnings
    )
    target_link_libraries(firmware PRIVATE keel_bsp_boot_weak)
endif()

if(BOARD STREQUAL "host_sim")
    enable_testing()
    add_subdirectory(tests)
endif()
