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

/**
 * @brief Stop SysTick and clear any pending SysTick interrupt before Boot -> App jump.
 */
void cortex_m_systick_deinit(void);

/**
 * @brief Audited Boot -> App Cortex-M launch trampoline.
 *
 * Masks IRQs, stops SysTick, clears NVIC ICER/ICPR (and MPU/Cache on CM3+), updates
 * SCB->VTOR, resets CONTROL to privileged MSP, and atomically switches MSP + branches.
 */
CORE_NORETURN void cortex_m_jump_to_image(uint32_t vector_addr);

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
