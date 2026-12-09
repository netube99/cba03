#include "bsp/bsp.h"
#include "bsp/bsp_boot.h"
#include "bsp/mcu/n32h473/mcu_port.h"
#include "board_internal.h"

#include "core/boot_handoff.h"
#include "core/types.h"

#include "n32h47x_48x.h"
#include "n32h47x_48x_rcc.h"

static bool g_reset_latched = false;
static uint32_t g_reset_cause = BOOT_RESET_NONE;
static uint32_t g_reset_raw = 0u;

CORE_WEAK drv_led_t *bsp_heartbeat_led(void)
{
    return NULL;
}

CORE_WEAK void bsp_emergency_write(const char *data, size_t len)
{
    UNUSED(data);
    UNUSED(len);
}

static void latch_reset_once(void)
{
    uint32_t cause = BOOT_RESET_NONE;

    if (g_reset_latched)
    {
        return;
    }
    g_reset_latched = true;

    g_reset_raw = RCC->CTRLSTS;
    if (RCC_GetFlagStatus(RCC_FLAG_IWDGRSTF) == SET)
    {
        cause |= BOOT_RESET_WDT;
    }
    if (RCC_GetFlagStatus(RCC_FLAG_SFTRSTF) == SET)
    {
        cause |= BOOT_RESET_SW;
    }
    if (RCC_GetFlagStatus(RCC_FLAG_PINRSTF) == SET)
    {
        cause |= BOOT_RESET_PIN;
    }
    if (RCC_GetFlagStatus(RCC_FLAG_PORRSTF) == SET)
    {
        cause |= BOOT_RESET_POR;
    }

    RCC->CTRLSTS |= RCC_CTRLSTS_RMRSTF;
    g_reset_cause = cause;
}

uint32_t bsp_boot_hw_reset_cause(uint32_t *out_raw)
{
    latch_reset_once();
    if (out_raw != NULL)
    {
        *out_raw = g_reset_raw;
    }
    return g_reset_cause;
}

keel_err_t board_clock_init_240mhz(void)
{
    latch_reset_once();
    return n32h473_clock_init_240mhz();
}

const char *bsp_clock_desc(void)
{
    return n32h473_clock_desc();
}

const char *bsp_reset_reason(void)
{
    latch_reset_once();
    return boot_reset_cause_str(g_reset_cause);
}

keel_err_t bsp_watchdog_init(uint32_t timeout_ms)
{
    UNUSED(timeout_ms);
    return KEEL_OK;
}

void bsp_watchdog_kick(void)
{
}
