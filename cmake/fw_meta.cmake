# Generates firmware metadata header (fw_meta_gen.h) at configure and build time.

set(FW_META_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(FW_META_SCRIPT "${CMAKE_SOURCE_DIR}/cmake/gen_fw_meta.cmake")
option(KEEL_LIVE_BUILD_TIME "Embed live wall-clock build timestamp (breaks no-op incremental builds)" OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(FW_META_BUILD_TYPE_ARG "Release")
else()
    set(FW_META_BUILD_TYPE_ARG "${CMAKE_BUILD_TYPE}")
endif()

# Per-target semantic version takes precedence over root project version so
# bumping app version never mutates boot's .fw_info metadata.
set(FW_META_VER_MAJOR_ARG "${PROJECT_VERSION_MAJOR}")
set(FW_META_VER_MINOR_ARG "${PROJECT_VERSION_MINOR}")
set(FW_META_VER_PATCH_ARG "${PROJECT_VERSION_PATCH}")
if(DEFINED KEEL_TARGET_VERSION AND NOT "${KEEL_TARGET_VERSION}" STREQUAL "")
    string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$" _ver_ok "${KEEL_TARGET_VERSION}")
    if(NOT _ver_ok)
        message(FATAL_ERROR "Invalid KEEL_TARGET_VERSION='${KEEL_TARGET_VERSION}'. Expected MAJOR.MINOR.PATCH.")
    endif()
    set(FW_META_VER_MAJOR_ARG "${CMAKE_MATCH_1}")
    set(FW_META_VER_MINOR_ARG "${CMAKE_MATCH_2}")
    set(FW_META_VER_PATCH_ARG "${CMAKE_MATCH_3}")
endif()

if(NOT DEFINED KEEL_TARGET OR "${KEEL_TARGET}" STREQUAL "")
    set(FW_META_TARGET_ARG "app")
else()
    set(FW_META_TARGET_ARG "${KEEL_TARGET}")
endif()

if(NOT DEFINED KEEL_TARGET_FW_ID OR "${KEEL_TARGET_FW_ID}" STREQUAL "")
    set(FW_META_FW_ID_ARG "0")
else()
    set(FW_META_FW_ID_ARG "${KEEL_TARGET_FW_ID}")
endif()

if(NOT DEFINED KEEL_ACTIVE_FLASH_ORIGIN OR "${KEEL_ACTIVE_FLASH_ORIGIN}" STREQUAL "")
    set(FW_META_IMAGE_ORIGIN_ARG "0")
else()
    set(FW_META_IMAGE_ORIGIN_ARG "${KEEL_ACTIVE_FLASH_ORIGIN}")
endif()

set(FW_META_ARGS
    "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
    "-DOUT_DIR=${FW_META_GEN_DIR}"
    "-DTARGET_NAME=${FW_META_TARGET_ARG}"
    "-DFW_ID=${FW_META_FW_ID_ARG}"
    "-DIMAGE_ORIGIN=${FW_META_IMAGE_ORIGIN_ARG}"
    "-DBOARD=${BOARD}"
    "-DBOARD_REV=${BOARD_REV}"
    "-DVER_MAJOR=${FW_META_VER_MAJOR_ARG}"
    "-DVER_MINOR=${FW_META_VER_MINOR_ARG}"
    "-DVER_PATCH=${FW_META_VER_PATCH_ARG}"
    "-DBUILD_TYPE=${FW_META_BUILD_TYPE_ARG}"
    "-DLIVE_BUILD_TIME=${KEEL_LIVE_BUILD_TIME}"
)

# Run once at configure time so generated/fw_meta_gen.h exists immediately.
execute_process(
    COMMAND "${CMAKE_COMMAND}" ${FW_META_ARGS} -P "${FW_META_SCRIPT}"
)

# Refresh on every build so git hash and dirty flag stay current without breaking incremental builds.
add_custom_target(fw_meta_update ALL
    COMMAND "${CMAKE_COMMAND}" ${FW_META_ARGS} -P "${FW_META_SCRIPT}"
    COMMENT "Checking firmware metadata"
)
