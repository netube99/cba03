#include "bsp/mcu/n32h473/mcu_port.h"
#include "core/osal_port.h"

#include "n32h47x_48x.h"

static volatile uint32_t g_tick_ms = 0u;

keel_err_t n32h473_timebase_init(void)
{
    uint32_t ticks = SystemCoreClock / 1000u;
    if ((ticks == 0u) || (SysTick_Config(ticks) != 0u))
    {
        return KEEL_ERR_IO;
    }

    /* Lower priority than 40 kHz FOC ISR (prio 0) and FDCAN2 (prio 2). */
    NVIC_SetPriority(SysTick_IRQn, 6u);
    return KEEL_OK;
}

/* Reason: CMSIS fixed vector name */
void SysTick_Handler(void); /* NOLINT(readability-identifier-naming) */
void SysTick_Handler(void)  /* NOLINT(readability-identifier-naming) */
{
    g_tick_ms++;
}

uint32_t osal_port_tick_ms(void)
{
    return g_tick_ms;
}

void osal_port_delay_ms(uint32_t ms)
{
    uint32_t start = g_tick_ms;
    while ((uint32_t)(g_tick_ms - start) < ms)
    {
        osal_port_idle();
    }
}
