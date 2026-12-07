#ifndef BSP_MCU_COMMON_CORTEX_M_DWT_H
#define BSP_MCU_COMMON_CORTEX_M_DWT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#if defined(__CORTEX_M) && (__CORTEX_M >= 3U)

/**
 * @brief Enable the Cortex-M DWT cycle counter for ISR/hard-RT timing.
 */
static inline void cortex_m_dwt_init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
#if (__CORTEX_M == 7U)
    DWT->LAR = 0xC5ACCE55u;
#endif
    DWT->CYCCNT = 0u;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

/**
 * @brief Read the raw 32-bit DWT CPU cycle counter.
 */
static inline uint32_t cortex_m_dwt_cycles(void)
{
    return DWT->CYCCNT;
}

/**
 * @brief Compute elapsed microseconds since @p start_cycles (wrap-safe).
 */
static inline uint32_t cortex_m_dwt_elapsed_us(uint32_t start_cycles, uint32_t cpu_hz)
{
    uint32_t cycles_per_us = cpu_hz / 1000000u;
    if (cycles_per_us == 0u)
    {
        return 0u;
    }
    return (uint32_t)(DWT->CYCCNT - start_cycles) / cycles_per_us;
}

#endif /* defined(__CORTEX_M) && (__CORTEX_M >= 3U) */

#ifdef __cplusplus
}
#endif

#endif /* BSP_MCU_COMMON_CORTEX_M_DWT_H */
