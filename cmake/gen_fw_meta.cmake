# Script invoked at configure time and on every build to keep fw_meta_gen.h current.

find_package(Git QUIET)
set(FW_GIT_HASH "nogit")
set(FW_GIT_DIRTY 0)

if(GIT_FOUND AND EXISTS "${SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short=8 HEAD
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE GIT_HASH_RES
        OUTPUT_VARIABLE GIT_HASH_OUT
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(GIT_HASH_RES EQUAL 0 AND NOT "${GIT_HASH_OUT}" STREQUAL "")
        set(FW_GIT_HASH "${GIT_HASH_OUT}")
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" status --porcelain --untracked-files=no
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE GIT_DIRTY_RES
        OUTPUT_VARIABLE GIT_DIRTY_OUT
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(GIT_DIRTY_RES EQUAL 0 AND NOT "${GIT_DIRTY_OUT}" STREQUAL "")
        set(FW_GIT_DIRTY 1)
    endif()
endif()

# Emit strict UTC timestamp (ISO-8601 Z). Default to Git commit timestamp so
# no-op incremental builds stay clean; honor SOURCE_DATE_EPOCH or LIVE_BUILD_TIME=ON.
if(DEFINED ENV{SOURCE_DATE_EPOCH} OR LIVE_BUILD_TIME)
    string(TIMESTAMP FW_BUILD_TIME "%Y-%m-%dT%H:%M:%SZ" UTC)
else()
    set(FW_BUILD_TIME "unknown")
    if(GIT_FOUND AND EXISTS "${SOURCE_DIR}/.git")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env TZ=UTC
                    "${GIT_EXECUTABLE}" log -1 --format=%cd --date=format-local:%Y-%m-%dT%H:%M:%SZ
            WORKING_DIRECTORY "${SOURCE_DIR}"
            RESULT_VARIABLE GIT_TIME_RES
            OUTPUT_VARIABLE GIT_TIME_OUT
            ERROR_QUIET
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(GIT_TIME_RES EQUAL 0 AND NOT "${GIT_TIME_OUT}" STREQUAL "")
            set(FW_BUILD_TIME "${GIT_TIME_OUT}")
        endif()
    endif()
endif()

if(NOT BUILD_TYPE OR "${BUILD_TYPE}" STREQUAL "")
    set(FW_BUILD_TYPE "Release")
else()
    set(FW_BUILD_TYPE "${BUILD_TYPE}")
endif()

if(NOT TARGET_NAME OR "${TARGET_NAME}" STREQUAL "")
    set(FW_TARGET_NAME "app")
else()
    set(FW_TARGET_NAME "${TARGET_NAME}")
endif()

if(NOT DEFINED FW_ID OR "${FW_ID}" STREQUAL "")
    set(FW_ID 0)
endif()

if(NOT DEFINED IMAGE_ORIGIN OR "${IMAGE_ORIGIN}" STREQUAL "")
    set(IMAGE_ORIGIN 0)
endif()

if(NOT VER_MAJOR)
    set(VER_MAJOR 0)
endif()
if(NOT VER_MINOR)
    set(VER_MINOR 0)
endif()
if(NOT VER_PATCH)
    set(VER_PATCH 0)
endif()

set(FW_GIT_TAG "${FW_GIT_HASH}")
if(FW_GIT_DIRTY EQUAL 1)
    set(FW_GIT_TAG "${FW_GIT_TAG}-dirty")
endif()

file(MAKE_DIRECTORY "${OUT_DIR}")

file(CONFIGURE
    OUTPUT "${OUT_DIR}/fw_meta_gen.h"
    CONTENT
"#ifndef FW_META_GEN_H
#define FW_META_GEN_H

#define FW_META_TARGET       \"${FW_TARGET_NAME}\"
#define FW_META_FW_ID        ${FW_ID}u
#define FW_META_IMAGE_ORIGIN ${IMAGE_ORIGIN}u
#define FW_META_BOARD        \"${BOARD}\"
#define FW_META_BOARD_REV    \"${BOARD_REV}\"
#define FW_META_VER_MAJOR    ${VER_MAJOR}u
#define FW_META_VER_MINOR    ${VER_MINOR}u
#define FW_META_VER_PATCH    ${VER_PATCH}u
#define FW_META_GIT_HASH     \"${FW_GIT_HASH}\"
#define FW_META_GIT_DIRTY    ${FW_GIT_DIRTY}u
#define FW_META_BUILD_TYPE   \"${FW_BUILD_TYPE}\"
#define FW_META_BUILD_TIME   \"${FW_BUILD_TIME}\"

#endif /* FW_META_GEN_H */
"
    @ONLY
    NEWLINE_STYLE LF
)

file(CONFIGURE
    OUTPUT "${OUT_DIR}/fw_meta_tag.txt"
    CONTENT "${FW_GIT_TAG}"
    @ONLY
    NEWLINE_STYLE LF
)
