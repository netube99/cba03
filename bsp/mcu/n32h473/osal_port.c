#include "core/osal_port.h"

#include "n32h47x_48x.h"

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
