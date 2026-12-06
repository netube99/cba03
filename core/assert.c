#include "core/assert.h"
#include "core/types.h"

#include <stddef.h>

static core_assert_handler_t g_assert_handler = NULL;

void core_assert_set_handler(core_assert_handler_t handler)
{
    g_assert_handler = handler;
}

CORE_NORETURN void core_assert_fail(const char *file, uint32_t line,
                                    const char *expr)
{
    if (g_assert_handler != NULL)
    {
        g_assert_handler(file, line, expr);
    }

    /* Fallback halt if no handler is registered or handler returns */
    for (;;)
    {
        UNUSED(file);
        UNUSED(line);
        UNUSED(expr);
    }
}
