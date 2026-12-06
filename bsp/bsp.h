#ifndef BSP_BSP_H
#define BSP_BSP_H

#include "core/err.h"
#include "core/types.h"
#include "drivers/led.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef enum
{
    BSP_FAULT_NONE = 0,
    BSP_FAULT_HARDFAULT = 1,
    BSP_FAULT_NMI = 2,
    BSP_FAULT_FATAL = 3,
} bsp_fault_type_t;

typedef struct
{
    bsp_fault_type_t type;
    uint32_t pc;
    uint32_t lr;
    uint32_t psr;
    uint32_t sp;
    uint32_t cfsr;
    uint32_t hfsr;
    uint32_t mmfar;
    uint32_t bfar;
    keel_err_t err;
} bsp_fault_info_t;

/**
 * @brief Stage 1: Clock tree, monotonic timebase, and early memory/watchdog setup.
 */
CORE_NODISCARD keel_err_t bsp_stage1_early_init(void);

/**
 * @brief Stage 2: Diagnostic communication bus and core/log sink setup.
 */
CORE_NODISCARD keel_err_t bsp_stage2_diag_init(void);

/**
 * @brief Stage 3: Board-level and external peripheral setup & self-check.
 */
CORE_NODISCARD keel_err_t bsp_stage3_device_init(void);

/**
 * @brief Return the primary heartbeat LED instance (valid after Stage 3).
 */
drv_led_t *bsp_heartbeat_led(void);

/**
 * @brief Return a human-readable description of the active system clock source.
 */
const char *bsp_clock_desc(void);

/**
 * @brief Return a human-readable description of the last reset reason.
 */
const char *bsp_reset_reason(void);

/**
 * @brief Retrieve and clear the saved fault record from the previous boot, if any.
 * @return true if a valid fault record was present.
 */
bool bsp_last_fault(bsp_fault_info_t *out_info);

/**
 * @brief Reload the hardware watchdog timer if enabled by the board.
 */
void bsp_watchdog_kick(void);

/**
 * @brief Emit emergency diagnostic bytes without relying on SysTick or locks.
 * @note  Safe to call from masked-IRQ assert/fatal paths (bounded register poll).
 */
void bsp_emergency_write(const char *data, size_t len);

/**
 * @brief Handle an unrecoverable firmware error without returning.
 * @param err Error code that triggered the fatal halt.
 */
CORE_NORETURN void bsp_fatal(keel_err_t err);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BSP_H */
