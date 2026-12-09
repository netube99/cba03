#ifndef BSP_BOARDS_DEMO_AT_START_L021_INTERNAL_H
#define BSP_BOARDS_DEMO_AT_START_L021_INTERNAL_H

#include "core/err.h"
#include "core/types.h"

/**
 * @brief Internal board helper: switch AT-START-L021 clock tree to 80 MHz.
 */
CORE_NODISCARD keel_err_t board_clock_init_80mhz(void);

/**
 * @brief Optional diag teardown hook (strong in bsp_diag.c, weak no-op in board_core.c).
 */
void board_diag_deinit(void);

/**
 * @brief Optional LED init hook (strong in bsp_led.c, weak no-op in board_core.c).
 */
CORE_NODISCARD keel_err_t board_led_init_all(void);

#endif /* BSP_BOARDS_DEMO_AT_START_L021_INTERNAL_H */
