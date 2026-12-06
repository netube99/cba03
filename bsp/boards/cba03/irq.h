#ifndef BSP_BOARDS_CBA03_IRQ_H
#define BSP_BOARDS_CBA03_IRQ_H

#include "bsp/bsp.h"

#ifdef __cplusplus
extern "C"
{
#endif

void cba03_fault_init(void);
bool cba03_fault_take_last(bsp_fault_info_t *out_info);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BOARDS_CBA03_IRQ_H */
