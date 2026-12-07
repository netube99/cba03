#include "bsp/bsp.h"
#include "board_rev_cfg.h"
#include "core/log.h"
#include "core/osal.h"
#include "host_port.h"

#include <stdio.h>
#include <stdlib.h>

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

keel_err_t bsp_stage1_early_init(void)
{
    return host_time_init();
}

static void host_log_stdout_sink(const char *data, size_t len, const void *ctx)
{
    UNUSED(ctx);
    if ((data != NULL) && (len > 0u))
    {
        (void)fwrite(data, 1u, len, stdout);
        (void)fflush(stdout);
    }
}

keel_err_t bsp_stage2_diag_init(void)
{
    log_init(host_log_stdout_sink, NULL, osal_get_tick_ms);
    log_set_level(LOG_LEVEL_INFO);
    return KEEL_OK;
}

keel_err_t bsp_stage3_device_init(void)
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

const char *bsp_clock_desc(void)
{
    return "host monotonic clock";
}

const char *bsp_reset_reason(void)
{
    return "host process";
}

bool bsp_last_fault(bsp_fault_info_t *out_info)
{
    if (out_info != NULL)
    {
        out_info->type = BSP_FAULT_NONE;
        out_info->pc = 0u;
        out_info->ra = 0u;
        out_info->sp = 0u;
        out_info->status = 0u;
        out_info->aux[0] = 0u;
        out_info->aux[1] = 0u;
        out_info->aux[2] = 0u;
        out_info->aux[3] = 0u;
        out_info->aux_desc = NULL;
        out_info->err = KEEL_OK;
    }
    return false;
}

void bsp_watchdog_kick(void)
{
}

void bsp_emergency_write(const char *data, size_t len)
{
    if ((data != NULL) && (len > 0u))
    {
        (void)fwrite(data, 1u, len, stderr);
        (void)fflush(stderr);
    }
}

CORE_NORETURN void bsp_fatal(keel_err_t err)
{
    (void)fprintf(stderr, "FATAL: %s (%d)\n", keel_err_str(err), (int)err);
    exit(1);
}
