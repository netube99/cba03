#ifndef BSP_BOARDS_AT_START_L021_FREERTOS_PORT_CFG_H
#define BSP_BOARDS_AT_START_L021_FREERTOS_PORT_CFG_H

/* clang-format off */
/* Reason: AT32L021C8T7 has 9 KB SRAM; tune minimal FreeRTOS stack & priorities */
#define configMAX_PRIORITIES                    5
#define configMINIMAL_STACK_SIZE                ((unsigned short)96)
/* clang-format on */

#endif /* BSP_BOARDS_AT_START_L021_FREERTOS_PORT_CFG_H */
