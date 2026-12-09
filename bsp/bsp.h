#ifndef BSP_BSP_H
#define BSP_BSP_H

#include "core/err.h"
#include "core/types.h"
#include "drivers/led.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define BSP_FAULT_AUX_COUNT 4u

typedef enum
{
    BSP_FAULT_NONE = 0,
    BSP_FAULT_EXCEPTION = 1,
    BSP_FAULT_NMI = 2,
    BSP_FAULT_FATAL = 3,
} bsp_fault_type_t;

typedef struct
{
    bsp_fault_type_t type;
    uint16_t owner_fw_id;
    uint32_t pc;
    uint32_t ra;
    uint32_t sp;
    uint32_t status;
    uint32_t aux[BSP_FAULT_AUX_COUNT];
    const char *aux_desc;
    keel_err_t err;
} bsp_fault_info_t;

/**
 * @brief Stage 1: Clock tree, monotonic timebase, and early memory/watchdog setup.
 * @note  Provided by optional board module 'stage_default'. Non-linear targets may
 *        call individual board primitives instead.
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
 * @return Pointer to the heartbeat LED, or NULL on headless boards without one.
 */
drv_led_t *bsp_heartbeat_led(void);

/**
 * @brief Return the active CPU core clock frequency in Hz.
 * @note  Implemented by each MCU clock module (e.g., bsp/mcu/<mcu>/clock.c).
 */
uint32_t bsp_cpu_clock_hz(void);

/**
 * @brief Return a human-readable description of the active system clock source.
 */
const char *bsp_clock_desc(void);

/**
 * @brief Return a human-readable description of the last reset reason.
 */
const char *bsp_reset_reason(void);

/**
 * @brief Inspect the saved fault record without clearing it (used by Bootloader).
 * @return true if a valid fault record is present.
 */
bool bsp_peek_fault(bsp_fault_info_t *out_info);

/**
 * @brief Retrieve and clear the saved fault record from the previous boot, if any.
 * @return true if a valid fault record was present.
 */
bool bsp_last_fault(bsp_fault_info_t *out_info);

/**
 * @brief Explicitly enable or reconfigure the hardware watchdog timer.
 * @param timeout_ms Desired timeout in milliseconds (0 = leave disabled).
 */
CORE_NODISCARD keel_err_t bsp_watchdog_init(uint32_t timeout_ms);

/**
 * @brief Reload the hardware watchdog timer if enabled by the board.
 */
void bsp_watchdog_kick(void);

/**
 * @brief Emit emergency diagnostic bytes without relying on tick ISRs or locks.
 * @note  Safe to call from masked-IRQ assert/fatal paths (bounded register poll).
 */
void bsp_emergency_write(const char *data, size_t len);

/**
 * @brief Optional board-level emergency hook invoked before fault persistence and reset.
 * @note  Default weak implementation is a no-op. Safety-critical boards (e.g., motor
 *        drives, power stages) should override this to immediately disable outputs.
 */
void bsp_fault_emergency_hook(void);

/**
 * @brief Handle an unrecoverable firmware error without returning.
 * @param err Error code that triggered the fatal halt.
 */
CORE_NORETURN void bsp_fatal(keel_err_t err);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BSP_H */
