#include "bsp/boards/cba03/irq.h"
#include "bsp/boards/cba03/bsp_can.h"
#include "bsp/bsp.h"
#include "bsp/mcu/n32h473/mcu_port.h"
#include "core/log.h"
#include "core/osal.h"

#include "n32h47x_48x.h"
#include "n32h47x_48x_iwdg.h"
#include "n32h47x_48x_rcc.h"

static const char *g_reset_reason = "unknown";

static keel_err_t dummy_led_write(void *ctx, bool level_high)
{
    UNUSED(ctx);
    UNUSED(level_high);
    return KEEL_OK;
}

static const drv_led_ops_t g_dummy_led_ops = {
    .init = NULL,
    .write = dummy_led_write,
    .toggle = NULL,
};

static drv_led_t g_heartbeat_led = {
    .ops = &g_dummy_led_ops,
    .ctx = NULL,
    .active_low = false,
    .is_on = false,
};

static void latch_reset_reason(void)
{
    if (RCC_GetFlagStatus(RCC_FLAG_IWDGRSTF) == SET)
    {
        g_reset_reason = "IWDG watchdog";
    }
    else if (RCC_GetFlagStatus(RCC_FLAG_SFTRSTF) == SET)
    {
        g_reset_reason = "software reset";
    }
    else if (RCC_GetFlagStatus(RCC_FLAG_PINRSTF) == SET)
    {
        g_reset_reason = "external pin reset";
    }
    else if (RCC_GetFlagStatus(RCC_FLAG_PORRSTF) == SET)
    {
        g_reset_reason = "power-on reset";
    }
    else
    {
        g_reset_reason = "other reset";
    }

    RCC->CTRLSTS |= RCC_CTRLSTS_RMRSTF;
}

static void uart_log_sink(const char *data, size_t len, const void *ctx)
{
    UNUSED(ctx);
    n32h473_uart3_write(data, len);
}

keel_err_t bsp_stage1_early_init(void)
{
    /* Relocate vector table to App base (0x08008000, preserving OpenBootloader). */
    SCB->VTOR = 0x08008000u;
    NVIC_SetPriorityGrouping(3u);

    cba03_fault_init();
    latch_reset_reason();

    keel_err_t err = n32h473_clock_init_240mhz();
    if (err != KEEL_OK)
    {
        return err;
    }

    err = n32h473_timebase_init();
    return err;
}

keel_err_t bsp_stage2_diag_init(void)
{
    keel_err_t err = n32h473_uart3_init(115200u);
    if (err != KEEL_OK)
    {
        return err;
    }

    log_init(uart_log_sink, NULL, osal_get_tick_ms);
    return KEEL_OK;
}

keel_err_t bsp_stage3_device_init(void)
{
    keel_err_t err = drv_led_init(&g_heartbeat_led);
    if (err != KEEL_OK)
    {
        return err;
    }

    err = cba03_can_init();
    return err;
}

drv_led_t *bsp_heartbeat_led(void)
{
    return &g_heartbeat_led;
}

const char *bsp_clock_desc(void)
{
    return n32h473_clock_desc();
}

const char *bsp_reset_reason(void)
{
    return g_reset_reason;
}

bool bsp_last_fault(bsp_fault_info_t *out_info)
{
    return cba03_fault_take_last(out_info);
}

void bsp_watchdog_kick(void)
{
    /* IWDG left disabled during initial SWD bring-up; easy to enable once stable. */
}

void bsp_emergency_write(const char *data, size_t len)
{
    n32h473_uart3_emergency_write(data, len);
}
