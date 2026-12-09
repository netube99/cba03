#include "bsp/bsp.h"
#include "board_internal.h"
#include "board_rev_cfg.h"

typedef struct
{
    const char *name;
    uint32_t pin_id;
    bool level_high;
} host_led_state_t;

static host_led_state_t g_hb_led_state = {
    .name = "HB_LED",
    .pin_id = BOARD_HB_LED_PIN_ID,
    .level_high = false,
};

static host_led_state_t g_status_led_state = {
    .name = "STATUS_LED",
    .pin_id = BOARD_STATUS_LED_PIN_ID,
    .level_high = false,
};

static keel_err_t host_led_write(void *ctx, bool level_high)
{
    host_led_state_t *st = (host_led_state_t *)ctx;

    if (st == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    st->level_high = level_high;
    return KEEL_OK;
}

static const drv_led_ops_t g_host_led_ops = {
    .init = NULL,
    .write = host_led_write,
    .toggle = NULL,
};

static drv_led_t g_hb_led = {
    .ops = &g_host_led_ops,
    .ctx = &g_hb_led_state,
    .active_low = false,
    .is_on = false,
};

static drv_led_t g_status_led = {
    .ops = &g_host_led_ops,
    .ctx = &g_status_led_state,
    .active_low = false,
    .is_on = false,
};

keel_err_t board_led_init_all(void)
{
    keel_err_t err = drv_led_init(&g_hb_led);
    if (err != KEEL_OK)
    {
        return err;
    }

    err = drv_led_init(&g_status_led);
    if (err != KEEL_OK)
    {
        return err;
    }

    return drv_led_set(&g_status_led, true);
}

drv_led_t *bsp_heartbeat_led(void)
{
    return &g_hb_led;
}
