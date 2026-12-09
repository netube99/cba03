#ifndef KEEL_CMSIS_HEADER
#error "Define KEEL_CMSIS_HEADER via keel_mcu_add_cortex_m() before compiling cortex_m_jump.c"
#endif

#include KEEL_CMSIS_HEADER
#include "cortex_m.h"

CORE_NORETURN void cortex_m_jump_to_image(uint32_t vector_addr)
{
    const uint32_t *vec = (const uint32_t *)(uintptr_t)vector_addr;
    uint32_t initial_sp = vec[0];
    uint32_t reset_handler = vec[1];

    __disable_irq();

    /* Stop SysTick and clear pending system exceptions */
    SysTick->CTRL = 0u;
    SysTick->LOAD = 0u;
    SysTick->VAL = 0u;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;

    /* Disable and clear all NVIC interrupts */
#if defined(__CORTEX_M) && (__CORTEX_M >= 3U)
    {
        uint32_t nvic_words = (SCnSCB->ICTR & SCnSCB_ICTR_INTLINESNUM_Msk) + 1u;
        if (nvic_words > 16u)
        {
            nvic_words = 16u;
        }
        for (uint32_t i = 0u; i < nvic_words; i++)
        {
            NVIC->ICER[i] = 0xFFFFFFFFu;
            NVIC->ICPR[i] = 0xFFFFFFFFu;
        }
    }
    __set_BASEPRI(0u);
    __set_FAULTMASK(0u);
#else
    NVIC->ICER[0] = 0xFFFFFFFFu;
    NVIC->ICPR[0] = 0xFFFFFFFFu;
#endif

#if defined(__MPU_PRESENT) && (__MPU_PRESENT == 1U)
    MPU->CTRL = 0u;
#endif

#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    SCB_CleanInvalidateDCache();
#endif
#if defined(__ICACHE_PRESENT) && (__ICACHE_PRESENT == 1U)
    SCB_InvalidateICache();
#endif

#if defined(__VTOR_PRESENT) && (__VTOR_PRESENT == 1U)
    SCB->VTOR = vector_addr;
#endif

    __set_CONTROL(0u);
    __DSB();
    __ISB();

    /* Atomic register-only MSP switch and branch (avoids -O0 post-MSP stack dereference) */
    __asm volatile("msr msp, %0\n"
                   "dsb\n"
                   "isb\n"
                   "bx  %1\n"
                   :
                   : "r"(initial_sp), "r"(reset_handler)
                   : "memory");

    for (;;)
    {
        __WFI();
    }
}
