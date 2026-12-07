#ifndef KEEL_CMSIS_HEADER
#error "Define KEEL_CMSIS_HEADER via keel_mcu_add_cortex_m() before compiling cortex_m_osal.c"
#endif

#include KEEL_CMSIS_HEADER
#include "core/osal_port.h"

uint32_t osal_port_irq_save(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

void osal_port_irq_restore(uint32_t state)
{
    __set_PRIMASK(state);
}

void osal_port_idle(void)
{
    __WFI();
}

void osal_port_wfi_from_irq_disabled(uint32_t saved_state)
{
    __DSB();
    __WFI();
    __set_PRIMASK(saved_state);
}
