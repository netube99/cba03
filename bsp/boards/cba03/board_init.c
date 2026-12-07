#include "bsp/boards/cba03/bsp_can.h"
#include "bsp/bsp.h"
#include "bsp/bsp_motor.h"
#include "bsp/mcu/n32h473/mcu_port.h"
#include "core/log.h"
#include "core/osal.h"
#include "cortex_m.h"

#include "n32h47x_48x.h"
#include "n32h47x_48x_rcc.h"

static const char *g_reset_reason = "unknown";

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

void bsp_fault_emergency_hook(void)
{
    /* Immediately cut power-stage gates before fault persistence and reset. */
    bsp_motor_stop();
}

keel_err_t bsp_stage1_early_init(void)
{
    SCB->VTOR = 0x08000000u;
    NVIC_SetPriorityGrouping(3u);

    latch_reset_reason();

    keel_err_t err = n32h473_clock_init_240mhz();
    if (err != KEEL_OK)
    {
        return err;
    }

    err = cortex_m_systick_init();
    if (err == KEEL_OK)
    {
        /* Lower priority than 40 kHz FOC ISR (prio 0). */
        NVIC_SetPriority(SysTick_IRQn, 6u);
    }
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
    return cba03_can_init();
}

drv_led_t *bsp_heartbeat_led(void)
{
    return NULL;
}

const char *bsp_clock_desc(void)
{
    return n32h473_clock_desc();
}

const char *bsp_reset_reason(void)
{
    return g_reset_reason;
}

void bsp_watchdog_kick(void)
{
}

void bsp_emergency_write(const char *data, size_t len)
{
    n32h473_uart3_emergency_write(data, len);
}
