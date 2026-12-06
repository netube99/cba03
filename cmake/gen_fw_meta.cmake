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

if(NOT VER_MAJOR)
    set(VER_MAJOR 0)
endif()
if(NOT VER_MINOR)
    set(VER_MINOR 0)
endif()
if(NOT VER_PATCH)
    set(VER_PATCH 0)
endif()

if(IMAGE_ROLE STREQUAL "boot")
    set(FW_IMAGE_TYPE_VAL "2u")
elseif(IMAGE_ROLE STREQUAL "recovery")
    set(FW_IMAGE_TYPE_VAL "3u")
else()
    set(FW_IMAGE_TYPE_VAL "1u")
endif()

set(FW_GIT_TAG "${FW_GIT_HASH}")
if(FW_GIT_DIRTY EQUAL 1)
    set(FW_GIT_TAG "${FW_GIT_TAG}-dirty")
endif()

file(MAKE_DIRECTORY "${OUT_DIR}")

file(WRITE "${OUT_DIR}/fw_meta_gen.h.tmp"
"#ifndef FW_META_GEN_H
#define FW_META_GEN_H

#define FW_META_BOARD      \"${BOARD}\"
#define FW_META_BOARD_REV  \"${BOARD_REV}\"
#define FW_META_IMAGE_TYPE ${FW_IMAGE_TYPE_VAL}
#define FW_META_VER_MAJOR  ${VER_MAJOR}u
#define FW_META_VER_MINOR  ${VER_MINOR}u
#define FW_META_VER_PATCH  ${VER_PATCH}u
#define FW_META_GIT_HASH   \"${FW_GIT_HASH}\"
#define FW_META_GIT_DIRTY  ${FW_GIT_DIRTY}u
#define FW_META_BUILD_TYPE \"${FW_BUILD_TYPE}\"
#define FW_META_BUILD_TIME \"${FW_BUILD_TIME}\"

#endif /* FW_META_GEN_H */
")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${OUT_DIR}/fw_meta_gen.h.tmp"
            "${OUT_DIR}/fw_meta_gen.h"
)
file(REMOVE "${OUT_DIR}/fw_meta_gen.h.tmp")

file(WRITE "${OUT_DIR}/fw_meta_tag.txt.tmp" "${FW_GIT_TAG}")
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${OUT_DIR}/fw_meta_tag.txt.tmp"
            "${OUT_DIR}/fw_meta_tag.txt"
)
file(REMOVE "${OUT_DIR}/fw_meta_tag.txt.tmp")
