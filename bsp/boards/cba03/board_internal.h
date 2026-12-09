#ifndef BSP_BOARDS_CBA03_BOARD_INTERNAL_H
#define BSP_BOARDS_CBA03_BOARD_INTERNAL_H

#include "core/err.h"

#ifdef __cplusplus
extern "C"
{
#endif

CORE_NODISCARD keel_err_t board_clock_init_240mhz(void);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BOARDS_CBA03_BOARD_INTERNAL_H */
