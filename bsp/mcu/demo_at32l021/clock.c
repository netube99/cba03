#include "cortex_m.h"
#include "mcu_port.h"

#define CLOCK_POLL_TIMEOUT 0x10000u

/* Reason: linker script symbol and GNU ld --wrap=SystemInit entry points */
/* NOLINTBEGIN(cert-dcl37-c,readability-identifier-naming) */
extern uint32_t _isr_vector_start[];
extern void __real_SystemInit(void);
CORE_USED void __wrap_SystemInit(void);

/*
 * Read-only vendor system_at32l021.c hardcodes SCB->VTOR = FLASH_BASE | 0x0.
 * Wrapping SystemInit restores VTOR to the active image's linked vector table
 * immediately after vendor early init, keeping third_party/ strictly read-only.
 */
CORE_USED void __wrap_SystemInit(void)
{
    __real_SystemInit();
    SCB->VTOR = (uint32_t)(uintptr_t)&_isr_vector_start[0];
    __DSB();
    __ISB();
}
/* NOLINTEND(cert-dcl37-c,readability-identifier-naming) */

static keel_err_t wait_crm_flag(uint32_t flag, uint32_t max_polls)
{
    uint32_t count = max_polls;
    while ((crm_flag_get(flag) != SET) && (count > 0u))
    {
        count--;
    }
    return (crm_flag_get(flag) == SET) ? KEEL_OK : KEEL_ERR_TIMEOUT;
}

keel_err_t at32l021_port_clock_init_80mhz(at32l021_clk_src_t *out_src)
{
    keel_err_t err = KEEL_OK;
    uint32_t count = CLOCK_POLL_TIMEOUT;
    at32l021_clk_src_t src = AT32L021_CLK_SRC_HEXT;

    crm_reset();

    /* 2 wait states required for 80 MHz HCLK on AT32L021 */
    flash_psr_set(FLASH_WAIT_CYCLE_2);

    crm_periph_clock_enable(CRM_PWC_PERIPH_CLOCK, TRUE);
    pwc_ldo_output_voltage_set(PWC_LDO_OUTPUT_1V2);

    /* Try external 8 MHz crystal (HEXT), fall back to internal 8 MHz HICK */
    crm_clock_source_enable(CRM_CLOCK_SOURCE_HEXT, TRUE);
    err = wait_crm_flag(CRM_HEXT_STABLE_FLAG, CLOCK_POLL_TIMEOUT);

    if (err == KEEL_OK)
    {
        src = AT32L021_CLK_SRC_HEXT;
        crm_pll_config(CRM_PLL_SOURCE_HEXT, CRM_PLL_MULT_10);
    }
    else
    {
        src = AT32L021_CLK_SRC_HICK_FALLBACK;
        crm_clock_source_enable(CRM_CLOCK_SOURCE_HEXT, FALSE);
        crm_clock_source_enable(CRM_CLOCK_SOURCE_HICK, TRUE);
        err = wait_crm_flag(CRM_HICK_STABLE_FLAG, CLOCK_POLL_TIMEOUT);
        if (err != KEEL_OK)
        {
            return err;
        }
        /* crm_pll_config(CRM_PLL_SOURCE_HICK) uses HICK/2 (4 MHz) -> x20 = 80 MHz */
        crm_pll_config(CRM_PLL_SOURCE_HICK, CRM_PLL_MULT_20);
    }

    crm_clock_source_enable(CRM_CLOCK_SOURCE_PLL, TRUE);
    err = wait_crm_flag(CRM_PLL_STABLE_FLAG, CLOCK_POLL_TIMEOUT);
    if (err != KEEL_OK)
    {
        return err;
    }

    crm_ahb_div_set(CRM_AHB_DIV_1);
    crm_apb2_div_set(CRM_APB2_DIV_1);
    crm_apb1_div_set(CRM_APB1_DIV_1);

    crm_sysclk_switch(CRM_SCLK_PLL);
    while ((crm_sysclk_switch_status_get() != CRM_SCLK_PLL) && (count > 0u))
    {
        count--;
    }
    if (crm_sysclk_switch_status_get() != CRM_SCLK_PLL)
    {
        return KEEL_ERR_TIMEOUT;
    }

    system_core_clock_update();
    if (out_src != NULL)
    {
        *out_src = src;
    }
    return KEEL_OK;
}

void at32l021_port_clock_deinit_hick(void)
{
    uint32_t count = CLOCK_POLL_TIMEOUT;

    if (crm_sysclk_switch_status_get() == CRM_SCLK_HICK)
    {
        return;
    }

    crm_clock_source_enable(CRM_CLOCK_SOURCE_HICK, TRUE);
    (void)wait_crm_flag(CRM_HICK_STABLE_FLAG, CLOCK_POLL_TIMEOUT);

    crm_sysclk_switch(CRM_SCLK_HICK);
    while ((crm_sysclk_switch_status_get() != CRM_SCLK_HICK) && (count > 0u))
    {
        count--;
    }

    crm_clock_source_enable(CRM_CLOCK_SOURCE_PLL, FALSE);
    crm_clock_source_enable(CRM_CLOCK_SOURCE_HEXT, FALSE);
    flash_psr_set(FLASH_WAIT_CYCLE_0);
    system_core_clock_update();
}

uint32_t bsp_cpu_clock_hz(void)
{
    return system_core_clock;
}
