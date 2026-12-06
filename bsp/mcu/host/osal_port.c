#include "host_port.h"
#include "core/osal_port.h"

#include <sched.h>
#include <stddef.h>

static bool g_irq_masked = false;
static host_wfi_hook_t g_wfi_hook = NULL;
static void *g_wfi_ctx = NULL;

void host_osal_set_wfi_hook(host_wfi_hook_t hook, void *ctx)
{
    g_wfi_hook = hook;
    g_wfi_ctx = ctx;
}

bool host_osal_is_irq_masked(void)
{
    return g_irq_masked;
}

uint32_t osal_port_irq_save(void)
{
    uint32_t prev = g_irq_masked ? 1u : 0u;
    g_irq_masked = true;
    return prev;
}

void osal_port_irq_restore(uint32_t state)
{
    g_irq_masked = (state != 0u);
}

void osal_port_idle(void)
{
    (void)sched_yield();
}

void osal_port_wfi_from_irq_disabled(uint32_t saved_state)
{
    bool was_masked = g_irq_masked;

    g_irq_masked = (saved_state != 0u);
    if (g_wfi_hook != NULL)
    {
        g_wfi_hook(was_masked, g_wfi_ctx);
        return;
    }
    (void)sched_yield();
}
