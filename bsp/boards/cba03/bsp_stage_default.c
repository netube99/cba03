#include "bsp/bsp.h"
#include "bsp/boards/cba03/bsp_can.h"
#include "board_internal.h"
#include "cortex_m.h"

#include "n32h47x_48x.h"

keel_err_t bsp_stage1_early_init(void)
{
    NVIC_SetPriorityGrouping(3u);

    keel_err_t err = board_clock_init_240mhz();
    if (err != KEEL_OK)
    {
        return err;
    }

    err = cortex_m_systick_init();
    if (err == KEEL_OK)
    {
        /* Lower priority than 40 kHz FOC ISR (prio 0). */
        NVIC_SetPriority(SysTick_IRQn, 6u);
    }
    return err;
}

keel_err_t bsp_stage3_device_init(void)
{
    return cba03_can_init();
}
