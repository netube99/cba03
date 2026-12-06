#ifndef BSP_MCU_COMMON_SEGGER_RTT_CONF_H
#define BSP_MCU_COMMON_SEGGER_RTT_CONF_H

#if defined(__has_include)
#if __has_include("segger_rtt_board_cfg.h")
#include "segger_rtt_board_cfg.h"
#endif
#endif

/* clang-format off */
/* Reason: SEGGER RTT configuration macros */
#ifndef RTT_USE_ASM
#define RTT_USE_ASM                         0
#endif

#ifndef SEGGER_RTT_MAX_NUM_UP_BUFFERS
#define SEGGER_RTT_MAX_NUM_UP_BUFFERS       (1)
#endif

#ifndef SEGGER_RTT_MAX_NUM_DOWN_BUFFERS
#define SEGGER_RTT_MAX_NUM_DOWN_BUFFERS     (1)
#endif

#ifndef BUFFER_SIZE_UP
#define BUFFER_SIZE_UP                      (512)
#endif

#ifndef BUFFER_SIZE_DOWN
#define BUFFER_SIZE_DOWN                    (16)
#endif

/* Never block when no debugger is attached (prevents watchdog resets) */
#ifndef SEGGER_RTT_MODE_DEFAULT
#define SEGGER_RTT_MODE_DEFAULT             SEGGER_RTT_MODE_NO_BLOCK_SKIP
#endif

/* Derive Cortex-M3/M4F/M7/M33 BASEPRI lock from NVIC priority bits
 * instead of hardcoding 0x50 (which masks high-priority ISRs on 3-bit NVICs). */
#ifndef SEGGER_RTT_PRIO_BITS
#ifdef __NVIC_PRIO_BITS
#define SEGGER_RTT_PRIO_BITS                __NVIC_PRIO_BITS
#else
#define SEGGER_RTT_PRIO_BITS                (4u)
#endif
#endif

#ifndef SEGGER_RTT_LOGICAL_MAX_PRIO
#define SEGGER_RTT_LOGICAL_MAX_PRIO         (5u)
#endif

#ifndef SEGGER_RTT_MAX_INTERRUPT_PRIORITY
#define SEGGER_RTT_MAX_INTERRUPT_PRIORITY \
    ((SEGGER_RTT_LOGICAL_MAX_PRIO) << (8u - (SEGGER_RTT_PRIO_BITS)))
#endif
/* clang-format on */

#endif /* BSP_MCU_COMMON_SEGGER_RTT_CONF_H */
