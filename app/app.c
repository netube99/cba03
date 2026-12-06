#include "app/app.h"
#include "app/app_common.h"
#include "bsp/bsp.h"

#include "core/err.h"
#include "core/log.h"
#include "core/osal.h"
#include "drivers/led.h"
#include "middleware/kv.h"

#define APP_HEARTBEAT_PERIOD_MS 500u
#define APP_KV_CAPACITY 4u
#define APP_KV_KEY_HB_PERIOD "hb_ms"

static kv_store_t g_kv;
static kv_slot_t g_kv_slots[APP_KV_CAPACITY];

int app_run(uint32_t max_cycles)
{
    keel_err_t err = KEEL_OK;
    uint32_t cycle = 0u;
    uint32_t last_wake_ms = 0u;
    uint32_t period_ms = APP_HEARTBEAT_PERIOD_MS;
    drv_led_t *hb_led = NULL;

    err = app_boot_stages_1_to_3();
    if (err != KEEL_OK)
    {
        return (int)err;
    }

    err = kv_store_init(&g_kv, g_kv_slots, APP_KV_CAPACITY);
    if (err != KEEL_OK)
    {
        return (int)err;
    }
    err = kv_set_u32(&g_kv, APP_KV_KEY_HB_PERIOD, APP_HEARTBEAT_PERIOD_MS);
    if (err != KEEL_OK)
    {
        return (int)err;
    }

    /* Stage 4: Baremetal periodic heartbeat loop */
    hb_led = bsp_heartbeat_led();
    LOG_I(APP_TAG, "[Stage 4] Entering baremetal periodic loop (period=%lu ms)",
          (unsigned long)APP_HEARTBEAT_PERIOD_MS);

    last_wake_ms = osal_get_tick_ms();
    while ((max_cycles == 0u) || (cycle < max_cycles))
    {
        cycle++;
        bsp_watchdog_kick();

        if (hb_led != NULL)
        {
            err = drv_led_toggle(hb_led);
            if (err != KEEL_OK)
            {
                LOG_W(APP_TAG, "Heartbeat LED toggle failed: %s",
                      keel_err_str(err));
            }
        }

        LOG_I(APP_TAG, "heartbeat #%lu (uptime=%lu ms)", (unsigned long)cycle,
              (unsigned long)osal_get_tick_ms());

        if (kv_get_u32(&g_kv, APP_KV_KEY_HB_PERIOD, &period_ms) != KEEL_OK)
        {
            period_ms = APP_HEARTBEAT_PERIOD_MS;
        }
        osal_delay_until(&last_wake_ms, period_ms);
    }

    LOG_I(APP_TAG, "Completed %lu cycles, exiting cleanly",
          (unsigned long)cycle);
    return 0;
}
