#ifndef BSP_MCU_COMMON_CORTEX_M_H
#define BSP_MCU_COMMON_CORTEX_M_H

#include <stdint.h>
#include "bsp/bsp.h"
#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Initialize the 1 kHz SysTick monotonic timebase backing osal_port_tick_ms().
 */
CORE_NODISCARD keel_err_t cortex_m_systick_init(void);

void SysTick_Handler(void);
void NMI_Handler(void);
void HardFault_Handler(void);
#ifndef KEEL_USE_FREERTOS
void SVC_Handler(void);
void PendSV_Handler(void);
#endif

#ifdef __cplusplus
}
#endif

#endif /* BSP_MCU_COMMON_CORTEX_M_H */
