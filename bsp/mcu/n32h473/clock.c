#include "bsp/mcu/n32h473/mcu_port.h"

#include "n32h47x_48x.h"
#include "n32h47x_48x_flash.h"
#include "n32h47x_48x_rcc.h"

#define CLOCK_POLL_LIMIT 500000u

static const char *g_clock_desc = "HSI default";

static bool wait_rcc_flag(uint8_t flag)
{
    for (uint32_t i = 0u; i < CLOCK_POLL_LIMIT; i++)
    {
        if (RCC_GetFlagStatus(flag) == SET)
        {
            return true;
        }
    }
    return false;
}

keel_err_t n32h473_clock_init_240mhz(void)
{
    /* Switch temporarily to HSI before reconfiguring PLL. */
    RCC_EnableHsi(ENABLE);
    if (!wait_rcc_flag(RCC_FLAG_HSIRDF))
    {
        return KEEL_ERR_TIMEOUT;
    }

    RCC_ConfigSysclk(RCC_SYSCLK_SRC_HSI);
    for (uint32_t i = 0u; i < CLOCK_POLL_LIMIT; i++)
    {
        if (RCC_GetSysclkSrc() == RCC_CFG_SCLKSTS_HSI)
        {
            break;
        }
    }

    RCC_EnablePll(DISABLE);

    /* Flash 5 wait states + ICACHE + Prefetch for 240 MHz execution. */
    FLASH_SetLatency(FLASH_LATENCY_5);
    FLASH_PrefetchBufSet(FLASH_PrefetchBuf_EN);
    FLASH_iCacheCmd(FLASH_iCache_EN);

    /* Bus prescalers: HCLK = SYSCLK / 1 (240 MHz), PCLK2 = HCLK / 2 (120 MHz),
     * PCLK1 = HCLK / 4 (60 MHz). */
    RCC_ConfigHclk(RCC_SYSCLK_DIV1);
    RCC_ConfigPclk2(RCC_HCLK_DIV2);
    RCC_ConfigPclk1(RCC_HCLK_DIV4);

    /* Start 24 MHz HSE; fall back to HSI if crystal fails. */
    RCC_ConfigHse(RCC_HSE_ENABLE);
    if (RCC_WaitHseStable() == SUCCESS)
    {
        /* 24 MHz / 4 * 40 / 1 = 240 MHz. */
        RCC_ConfigPll(RCC_PLL_SRC_HSE, RCC_PLL_PRE_4, RCC_PLL_MUL_40,
                      RCC_PLLOUT_DIV_1);
        RCC_EnablePll(ENABLE);
        if (wait_rcc_flag(RCC_FLAG_PLLRDF))
        {
            RCC_ConfigSysclk(RCC_SYSCLK_SRC_PLL);
            for (uint32_t i = 0u; i < CLOCK_POLL_LIMIT; i++)
            {
                if (RCC_GetSysclkSrc() == RCC_CFG_SCLKSTS_PLL)
                {
                    SystemCoreClockUpdate();
                    g_clock_desc = "HSE 24MHz -> PLL 240MHz";
                    return KEEL_OK;
                }
            }
        }
    }

    SystemCoreClockUpdate();
    g_clock_desc = "HSI fallback";
    return KEEL_ERR_TIMEOUT;
}

const char *n32h473_clock_desc(void)
{
    return g_clock_desc;
}

uint32_t bsp_cpu_clock_hz(void)
{
    return SystemCoreClock;
}
