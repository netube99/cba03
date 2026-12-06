#ifndef CORE_ASSERT_H
#define CORE_ASSERT_H

#include <stdint.h>
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

#if defined(__cplusplus)
#define CORE_STATIC_ASSERT(cond, msg) static_assert(cond, msg)
#else
#define CORE_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#endif

/**
 * @brief Callback invoked when @ref CORE_ASSERT fails.
 */
typedef void (*core_assert_handler_t)(const char *file, uint32_t line,
                                      const char *expr);

/**
 * @brief Register a custom handler for assertion failures (e.g. bsp_fatal).
 */
void core_assert_set_handler(core_assert_handler_t handler);

/**
 * @brief Internal assertion failure entry point (do not call directly).
 */
CORE_NORETURN void core_assert_fail(const char *file, uint32_t line,
                                    const char *expr);

#define CORE_ASSERT(cond)                                          \
    do                                                             \
    {                                                              \
        if (!(cond))                                               \
        {                                                          \
            core_assert_fail(__FILE__, (uint32_t)__LINE__, #cond); \
        }                                                          \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif /* CORE_ASSERT_H */
