# Generates build-scoped OSAL static storage sizing header (keel_osal_cfg.h)
# without leaking RTOS headers or macros into Zone A (core/drivers/middleware).

set(KEEL_OSAL_CFG_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${KEEL_OSAL_CFG_DIR}")

if(KEEL_OSAL_BACKEND STREQUAL "baremetal")
    set(KEEL_OSAL_STORAGE_TYPE_EFF "uintptr_t")
    if(DEFINED KEEL_OSAL_MUTEX_STORAGE_WORDS)
        set(KEEL_OSAL_MUTEX_WORDS_EXPR "${KEEL_OSAL_MUTEX_STORAGE_WORDS}u")
    else()
        set(KEEL_OSAL_MUTEX_WORDS_EXPR "1u")
    endif()
    if(DEFINED KEEL_OSAL_SEM_STORAGE_WORDS)
        set(KEEL_OSAL_SEM_WORDS_EXPR "${KEEL_OSAL_SEM_STORAGE_WORDS}u")
    else()
        set(KEEL_OSAL_SEM_WORDS_EXPR "2u")
    endif()
    set(KEEL_OSAL_CFG_BODY
"typedef ${KEEL_OSAL_STORAGE_TYPE_EFF} osal_storage_word_t;
#define OSAL_MUTEX_STORAGE_WORDS ${KEEL_OSAL_MUTEX_WORDS_EXPR}
#define OSAL_SEM_STORAGE_WORDS ${KEEL_OSAL_SEM_WORDS_EXPR}")
else()
    set(KEEL_OSAL_STORAGE_TYPE_EFF "uint64_t")
    if(DEFINED KEEL_OSAL_MUTEX_STORAGE_WORDS)
        set(KEEL_OSAL_MUTEX_BLOCK
"#define OSAL_MUTEX_STORAGE_WORDS ${KEEL_OSAL_MUTEX_STORAGE_WORDS}u")
    else()
        set(KEEL_OSAL_MUTEX_BLOCK
"#if (UINTPTR_MAX > 0xFFFFFFFFu)
#define OSAL_MUTEX_STORAGE_WORDS 24u
#else
#define OSAL_MUTEX_STORAGE_WORDS 12u
#endif")
    endif()
    if(DEFINED KEEL_OSAL_SEM_STORAGE_WORDS)
        set(KEEL_OSAL_SEM_BLOCK
"#define OSAL_SEM_STORAGE_WORDS ${KEEL_OSAL_SEM_STORAGE_WORDS}u")
    else()
        set(KEEL_OSAL_SEM_BLOCK
"#if (UINTPTR_MAX > 0xFFFFFFFFu)
#define OSAL_SEM_STORAGE_WORDS 24u
#else
#define OSAL_SEM_STORAGE_WORDS 12u
#endif")
    endif()
    set(KEEL_OSAL_CFG_BODY
"typedef ${KEEL_OSAL_STORAGE_TYPE_EFF} osal_storage_word_t;
${KEEL_OSAL_MUTEX_BLOCK}
${KEEL_OSAL_SEM_BLOCK}")
endif()

file(WRITE "${KEEL_OSAL_CFG_DIR}/keel_osal_cfg.h.tmp"
"#ifndef KEEL_OSAL_CFG_H
#define KEEL_OSAL_CFG_H

#include <stdint.h>

${KEEL_OSAL_CFG_BODY}

#endif /* KEEL_OSAL_CFG_H */
")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${KEEL_OSAL_CFG_DIR}/keel_osal_cfg.h.tmp"
            "${KEEL_OSAL_CFG_DIR}/keel_osal_cfg.h"
)
file(REMOVE "${KEEL_OSAL_CFG_DIR}/keel_osal_cfg.h.tmp")
