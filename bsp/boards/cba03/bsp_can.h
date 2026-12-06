#ifndef BSP_BOARDS_CBA03_BSP_CAN_H
#define BSP_BOARDS_CBA03_BSP_CAN_H

#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

CORE_NODISCARD keel_err_t cba03_can_init(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BOARDS_CBA03_BSP_CAN_H */
