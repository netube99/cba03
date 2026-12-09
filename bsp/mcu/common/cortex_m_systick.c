#ifndef KEEL_CMSIS_HEADER
#error "Define KEEL_CMSIS_HEADER via keel_mcu_add_cortex_m() before compiling cortex_m_systick.c"
#endif

#include KEEL_CMSIS_HEADER
#include "cortex_m.h"
#include "core/osal_port.h"

static volatile uint32_t g_tick_ms = 0u;

#ifdef KEEL_USE_FREERTOS
extern void osal_freertos_systick_hook(void);
#endif

void SysTick_Handler(void)
{
    g_tick_ms++;
#ifdef KEEL_USE_FREERTOS
    osal_freertos_systick_hook();
#endif
}

keel_err_t cortex_m_systick_init(void)
{
    uint32_t ticks = bsp_cpu_clock_hz() / 1000u;

    g_tick_ms = 0u;
    if ((ticks == 0u) || (SysTick_Config(ticks) != 0u))
    {
        return KEEL_ERR_FAIL;
    }
    return KEEL_OK;
}

void cortex_m_systick_deinit(void)
{
    SysTick->CTRL = 0u;
    SysTick->LOAD = 0u;
    SysTick->VAL = 0u;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;
}

uint32_t osal_port_tick_ms(void)
{
    return g_tick_ms;
}

void osal_port_delay_ms(uint32_t ms)
{
    uint32_t start = g_tick_ms;
    uint32_t target = (ms < UINT32_MAX) ? (ms + 1u) : UINT32_MAX;

    if ((ms == 0u) || (__get_PRIMASK() != 0u))
    {
        return;
    }

    /* Wait until (ms + 1) tick edges elapse so delay is at least ms */
    while ((uint32_t)(g_tick_ms - start) < target)
    {
        __WFI();
    }
}
