#ifndef BSP_BSP_BOOT_H
#define BSP_BSP_BOOT_H

#include "core/boot_handoff.h"
#include "core/err.h"
#include "core/fw_info.h"
#include "core/types.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Read and validate the cross-reset Boot <-> App handoff packet from RAM_HANDOFF.
 * @return KEEL_OK if valid, KEEL_ERR_NOT_FOUND if absent/cold-boot/standalone.
 */
CORE_NODISCARD keel_err_t bsp_boot_handoff_read(boot_handoff_t *out_pkt);

/**
 * @brief Seal and commit a handoff packet to fixed RAM_HANDOFF (with cache flush).
 * @return KEEL_OK on success, KEEL_ERR_NOT_SUPPORTED in standalone mode (RAM_HANDOFF=0).
 */
CORE_NODISCARD keel_err_t bsp_boot_handoff_write(const boot_handoff_t *pkt);

/**
 * @brief Read and validate the Tier-1 persistent backup token (survives Standby).
 */
bool bsp_boot_token_read(boot_token_t *out_tok);

/**
 * @brief Write the Tier-1 persistent backup token (token + ~token).
 */
CORE_NODISCARD keel_err_t bsp_boot_token_write(const boot_token_t *tok);

/**
 * @brief Clear the Tier-1 persistent backup token.
 */
void bsp_boot_token_clear(void);

/**
 * @brief Latch and clear MCU hardware reset/wakeup flags (idempotent per boot).
 * @param out_raw Optional raw hardware register snapshot.
 * @return Normalized BOOT_RESET_* bitmask.
 */
uint32_t bsp_boot_hw_reset_cause(uint32_t *out_raw);

/**
 * @brief Inspect and validate the firmware image stored in the slot for @p fw_id.
 *
 * Verifies vector table bounds, fixed-offset .fw_info magic, fw_id, and image_origin.
 */
CORE_NODISCARD keel_err_t bsp_boot_slot_inspect(uint16_t fw_id, fw_info_t *out_info);

/**
 * @brief Confirm the currently running image is healthy (clears rollback attempt counter).
 */
void bsp_boot_confirm_image(void);

/**
 * @brief Teardown minimal Boot peripherals and jump directly to @p fw_id's Flash slot.
 */
CORE_NORETURN void bsp_boot_jump(uint16_t fw_id);

/**
 * @brief Request a target/mode transition via Tier-1 token + RAM_HANDOFF and trigger soft reset.
 */
CORE_NORETURN void bsp_boot_reboot_to(uint16_t target_fw_id, boot_cmd_t cmd, uint32_t cmd_arg);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BSP_BOOT_H */
