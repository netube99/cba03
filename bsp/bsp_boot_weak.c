#include "bsp/bsp.h"
#include "bsp/bsp_boot.h"

#include "core/types.h"

#include <stddef.h>

/*
 * Default weak standalone stubs for bsp_boot.h.
 * Linked only when KEEL_ACTIVE_SLOT == "standalone" so single-firmware boards
 * need zero Bootloader boilerplate in board_core.c, while multi-firmware builds
 * still fail fast at link time if any bsp_boot_* contract symbol is missing.
 */

CORE_WEAK keel_err_t bsp_boot_handoff_read(boot_handoff_t *out_pkt)
{
    if (out_pkt == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    return KEEL_ERR_NOT_FOUND;
}

CORE_WEAK keel_err_t bsp_boot_handoff_write(const boot_handoff_t *pkt)
{
    if (pkt == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    return KEEL_ERR_NOT_SUPPORTED;
}

CORE_WEAK bool bsp_boot_token_read(boot_token_t *out_tok)
{
    UNUSED(out_tok);
    return false;
}

CORE_WEAK keel_err_t bsp_boot_token_write(const boot_token_t *tok)
{
    if (tok == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    return KEEL_ERR_NOT_SUPPORTED;
}

CORE_WEAK void bsp_boot_token_clear(void)
{
}

CORE_WEAK uint32_t bsp_boot_hw_reset_cause(uint32_t *out_raw)
{
    if (out_raw != NULL)
    {
        *out_raw = 0u;
    }
    return BOOT_RESET_NONE;
}

CORE_WEAK keel_err_t bsp_boot_slot_inspect(uint16_t fw_id, fw_info_t *out_info)
{
    UNUSED(fw_id);
    UNUSED(out_info);
    return KEEL_ERR_NOT_SUPPORTED;
}

CORE_WEAK void bsp_boot_confirm_image(void)
{
}

CORE_WEAK CORE_NORETURN void bsp_boot_jump(uint16_t fw_id)
{
    UNUSED(fw_id);
    bsp_fatal(KEEL_ERR_NOT_SUPPORTED);
}

CORE_WEAK CORE_NORETURN void bsp_boot_reboot_to(uint16_t target_fw_id, boot_cmd_t cmd,
                                                uint32_t cmd_arg)
{
    UNUSED(target_fw_id);
    UNUSED(cmd);
    UNUSED(cmd_arg);
    bsp_fatal(KEEL_ERR_NOT_SUPPORTED);
}
