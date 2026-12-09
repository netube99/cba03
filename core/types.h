#ifndef CORE_TYPES_H
#define CORE_TYPES_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
#define CORE_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define CORE_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

CORE_STATIC_ASSERT(CHAR_BIT == 8, "keel requires 8-bit char targets (CHAR_BIT == 8)");

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(arr) (sizeof(arr) / sizeof((arr)[0]))
#endif

#ifndef UNUSED
#define UNUSED(x) ((void)(x))
#endif

/**
 * @brief Explicitly discard a CORE_NODISCARD return value on best-effort paths.
 */
#ifndef CORE_IGNORE_RESULT
#define CORE_IGNORE_RESULT(expr) \
    do                           \
    {                            \
        if (expr)                \
        {                        \
        }                        \
    } while (0)
#endif

#if defined(__GNUC__) || defined(__clang__) || defined(__ARMCC_VERSION)
#define CORE_USED __attribute__((used))
#define CORE_WEAK __attribute__((weak))
#define CORE_SECTION(sec) __attribute__((section(sec)))
#define CORE_NODISCARD __attribute__((warn_unused_result))
#define CORE_ALIGNED(n) __attribute__((aligned(n)))
#elif defined(__ICCARM__)
#define CORE_USED __root
#define CORE_WEAK __weak
#define CORE_SECTION(sec) __attribute__((section(sec)))
#define CORE_NODISCARD
#define CORE_ALIGNED(n) __attribute__((aligned(n)))
#else
#error "Unsupported compiler: define CORE_USED/CORE_WEAK/CORE_SECTION/CORE_ALIGNED in core/types.h"
#endif

#if defined(__cplusplus)
#define CORE_NORETURN [[noreturn]]
#else
#define CORE_NORETURN _Noreturn
#endif

#endif /* CORE_TYPES_H */
