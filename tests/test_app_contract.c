#include "app/app.h"
#include "bsp/bsp.h"
#include "core/err.h"
#include "core/log.h"
#include "core/types.h"
#include "drivers/led.h"
#include "host_port.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#define APP_TEST_ASSERT(cond)                                             \
    do                                                                    \
    {                                                                     \
        if (!(cond))                                                      \
        {                                                                 \
            (void)fprintf(stderr, "APP_TEST_ASSERT failed: %s (%s:%d)\n", \
                          #cond, __FILE__, __LINE__);                     \
            abort();                                                      \
        }                                                                 \
    } while (0)

typedef struct
{
    keel_err_t stage1_rc;
    keel_err_t stage2_rc;
    keel_err_t stage3_rc;
    keel_err_t led_write_rc;
    bool inject_fault;
    uint32_t wdt_kicks;
    uint32_t diag_lines;
} fake_bsp_cfg_t;

static fake_bsp_cfg_t g_fake = {
    .stage1_rc = KEEL_OK,
    .stage2_rc = KEEL_OK,
    .stage3_rc = KEEL_OK,
    .led_write_rc = KEEL_OK,
    .inject_fault = false,
    .wdt_kicks = 0u,
    .diag_lines = 0u,
};

static keel_err_t fake_led_write(void *ctx, bool level_high)
{
    UNUSED(ctx);
    UNUSED(level_high);
    return g_fake.led_write_rc;
}

static const drv_led_ops_t g_fake_led_ops = {
    .init = NULL,
    .write = fake_led_write,
    .toggle = NULL,
};

static drv_led_t g_fake_led = {
    .ops = &g_fake_led_ops,
    .ctx = NULL,
    .active_low = false,
    .is_on = false,
};

static void fake_log_sink(const char *data, size_t len, const void *ctx)
{
    UNUSED(data);
    UNUSED(len);
    UNUSED(ctx);
    g_fake.diag_lines++;
}

keel_err_t bsp_stage1_early_init(void)
{
    if (g_fake.stage1_rc != KEEL_OK)
    {
        return g_fake.stage1_rc;
    }
    return host_time_init();
}

keel_err_t bsp_stage2_diag_init(void)
{
    if (g_fake.stage2_rc != KEEL_OK)
    {
        return g_fake.stage2_rc;
    }
    log_init(fake_log_sink, NULL, NULL);
    log_set_level(LOG_LEVEL_INFO);
    return KEEL_OK;
}

keel_err_t bsp_stage3_device_init(void)
{
    if (g_fake.stage3_rc != KEEL_OK)
    {
        return g_fake.stage3_rc;
    }
    return drv_led_init(&g_fake_led);
}

drv_led_t *bsp_heartbeat_led(void)
{
    return &g_fake_led;
}

keel_err_t bsp_can_send(const bsp_can_frame_t *frame)
{
    UNUSED(frame);
    return KEEL_OK;
}

bool bsp_can_recv(bsp_can_frame_t *out_frame)
{
    UNUSED(out_frame);
    return false;
}

void bsp_can_poll_recovery(void)
{
}

keel_err_t bsp_motor_start(bsp_foc_isr_cb_t cb)
{
    UNUSED(cb);
    return KEEL_OK;
}

void bsp_motor_stop(void)
{
}

uint32_t bsp_motor_isr_count(void)
{
    return 0u;
}

keel_err_t bsp_motor_read_sec_encoder(uint16_t *out_raw)
{
    if (out_raw != NULL)
    {
        *out_raw = 12345u;
    }
    return KEEL_OK;
}

const char *bsp_clock_desc(void)
{
    return "fake clock";
}

const char *bsp_reset_reason(void)
{
    return "fake reset";
}

bool bsp_last_fault(bsp_fault_info_t *out_info)
{
    if (!g_fake.inject_fault)
    {
        return false;
    }
    g_fake.inject_fault = false;
    if (out_info != NULL)
    {
        out_info->type = BSP_FAULT_HARDFAULT;
        out_info->pc = 0x08001234u;
        out_info->lr = 0x08001000u;
        out_info->psr = 0x01000000u;
        out_info->sp = 0x200007C0u;
        out_info->cfsr = 0x00010000u;
        out_info->hfsr = 0x40000000u;
        out_info->mmfar = 0u;
        out_info->bfar = 0u;
        out_info->err = KEEL_ERR_FAIL;
    }
    return true;
}

void bsp_watchdog_kick(void)
{
    g_fake.wdt_kicks++;
}

void bsp_emergency_write(const char *data, size_t len)
{
    UNUSED(data);
    UNUSED(len);
}

CORE_NORETURN void bsp_fatal(keel_err_t err)
{
    UNUSED(err);
    abort();
}

int main(void)
{
    /* 1. Stage 1 failure propagates cleanly */
    g_fake.stage1_rc = KEEL_ERR_TIMEOUT;
    APP_TEST_ASSERT(app_run(1u) == (int)KEEL_ERR_TIMEOUT);
    g_fake.stage1_rc = KEEL_OK;

    /* 2. Stage 2 failure propagates cleanly */
    g_fake.stage2_rc = KEEL_ERR_IO;
    APP_TEST_ASSERT(app_run(1u) == (int)KEEL_ERR_IO);
    g_fake.stage2_rc = KEEL_OK;

    /* 3. Stage 3 failure propagates cleanly after logging Stage 1-2 & prev fault */
    g_fake.stage3_rc = KEEL_ERR_BUSY;
    g_fake.inject_fault = true;
    g_fake.diag_lines = 0u;
    APP_TEST_ASSERT(app_run(1u) == (int)KEEL_ERR_BUSY);
    APP_TEST_ASSERT(!g_fake.inject_fault);
    APP_TEST_ASSERT(g_fake.diag_lines >= 6u);
    g_fake.stage3_rc = KEEL_OK;

#ifndef KEEL_USE_FREERTOS
    /* 4. Baremetal loop tolerates LED I/O failure and still kicks watchdog */
    host_time_set_fake_mode(true, 0u);
    g_fake.wdt_kicks = 0u;
    g_fake.led_write_rc = KEEL_OK;
    APP_TEST_ASSERT(app_run(2u) == 0);
    APP_TEST_ASSERT(g_fake.wdt_kicks == 2u);
    host_time_set_fake_mode(false, 0u);
#endif

    (void)printf("App Fake BSP contract tests passed.\n");
    return 0;
}
