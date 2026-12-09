#include "bsp/bsp.h"
#include "board_internal.h"
#include "cortex_m.h"

#define BOARD_DEFAULT_WDT_TIMEOUT_MS 2000u

keel_err_t bsp_stage1_early_init(void)
{
    keel_err_t err = board_clock_init_80mhz();
    if (err != KEEL_OK)
    {
        return err;
    }

    err = bsp_watchdog_init(BOARD_DEFAULT_WDT_TIMEOUT_MS);
    if (err != KEEL_OK)
    {
        return err;
    }

    return cortex_m_systick_init();
}

keel_err_t bsp_stage3_device_init(void)
{
    return board_led_init_all();
}
