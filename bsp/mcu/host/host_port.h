#ifndef BSP_MCU_HOST_PORT_H
#define BSP_MCU_HOST_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "bsp/bsp.h"
#include "core/boot_handoff.h"
#include "core/err.h"
#include "core/fw_info.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Initialize the host monotonic clock backing osal_port_tick_ms().
 */
CORE_NODISCARD keel_err_t host_time_init(void);

/**
 * @brief Enable or disable deterministic fake-tick mode for host unit tests.
 */
void host_time_set_fake_mode(bool enabled, uint32_t initial_ms);

/**
 * @brief Advance simulated time in fake-tick mode by @p delta_ms milliseconds.
 */
void host_time_advance_ms(uint32_t delta_ms);

/**
 * @brief Test hook invoked when host osal_port_wfi_from_irq_disabled() sleeps.
 */
typedef void (*host_wfi_hook_t)(bool irq_was_masked, void *ctx);

/**
 * @brief Register an optional host WFI callback for lost-wakeup contract tests.
 */
void host_osal_set_wfi_hook(host_wfi_hook_t hook, void *ctx);

/**
 * @brief Return true if host simulated interrupts are currently masked.
 */
bool host_osal_is_irq_masked(void);

/* --- Host multi-firmware retention & lifecycle simulation --- */

typedef enum
{
    HOST_BOOT_TRAP_JUMP = 1,
    HOST_BOOT_TRAP_REBOOT = 2,
    HOST_BOOT_TRAP_FATAL = 3,
} host_boot_trap_kind_t;

typedef struct
{
    host_boot_trap_kind_t kind;
    uint16_t target_fw_id;
    boot_cmd_t cmd;
    uint32_t cmd_arg;
    keel_err_t err;
} host_boot_trap_event_t;

typedef void (*host_boot_trap_fn_t)(const host_boot_trap_event_t *ev, void *ctx);

/**
 * @brief Reset all simulated BPR, retained RAM, fault slot, and default app image state.
 */
void host_sim_retention_reset_all(void);

/**
 * @brief Simulate a hardware reset with realistic silicon retention physics.
 *
 * - BOOT_RESET_POR: clears Tier-1 BPR and poisons Tier-2 RAM_HANDOFF & RAM_FAULT with 0xA5.
 * - BOOT_RESET_STANDBY: preserves Tier-1 BPR; poisons Tier-2 RAM_HANDOFF & RAM_FAULT with 0xA5.
 * - SW / WDT / PIN: preserves Tier-1 BPR, Tier-2 RAM_HANDOFF, and RAM_FAULT.
 */
void host_sim_trigger_reset(uint32_t reset_cause);

/**
 * @brief Configure simulated Flash slot metadata for bsp_boot_slot_inspect().
 */
void host_sim_set_slot_image(uint16_t fw_id, bool valid, const fw_info_t *info);

/**
 * @brief Inject a persisted fault record into simulated RAM_FAULT.
 */
void host_sim_inject_fault(const bsp_fault_info_t *fault);

/**
 * @brief Register a test trap invoked on bsp_boot_jump / bsp_boot_reboot_to / bsp_fatal.
 */
void host_sim_set_boot_trap(host_boot_trap_fn_t fn, void *ctx);

/* Internal host MCU backing functions used by host_sim board_core.c */
uint32_t host_sim_reset_epoch(void);
uint32_t host_sim_latch_hw_reset(uint32_t *out_raw);
bool host_sim_handoff_read_raw(uint8_t *out_buf, size_t len);
void host_sim_handoff_write_raw(const uint8_t *buf, size_t len);
bool host_sim_bpr_read(uint32_t *out_raw, uint32_t *out_inv);
void host_sim_bpr_write(uint32_t raw, uint32_t raw_inv);
void host_sim_bpr_clear(void);
bool host_sim_fault_read(bsp_fault_info_t *out_info, bool clear_record);
keel_err_t host_sim_slot_inspect(uint16_t fw_id, fw_info_t *out_info);
void host_sim_dispatch_trap(const host_boot_trap_event_t *ev);

#ifdef __cplusplus
}
#endif

#endif /* BSP_MCU_HOST_PORT_H */
