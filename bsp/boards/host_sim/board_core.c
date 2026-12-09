#include "bsp/bsp.h"
#include "bsp/bsp_boot.h"
#include "board_internal.h"
#include "host_port.h"
#include "keel_memory_map.h"

#include "core/boot_handoff.h"
#include "core/fw_info.h"
#include "core/types.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t g_latched_epoch = 0u;
static uint32_t g_reset_cause = BOOT_RESET_NONE;
static uint32_t g_reset_raw = 0u;

CORE_WEAK keel_err_t board_led_init_all(void)
{
    return KEEL_OK;
}

CORE_WEAK drv_led_t *bsp_heartbeat_led(void)
{
    return NULL;
}

static void host_latch_reset_once(void)
{
    boot_handoff_t handoff;
    const fw_info_t *self_info = fw_info_get();
    bool is_boot = (self_info != NULL) && (self_info->fw_id == FW_ID_BOOT);
    uint32_t epoch = host_sim_reset_epoch();

    if (g_latched_epoch == epoch)
    {
        return;
    }
    g_latched_epoch = epoch;

    if (!is_boot && (bsp_boot_handoff_read(&handoff) == KEEL_OK) &&
        ((handoff.flags & BOOT_HANDOFF_FLAG_HANDED_OFF) != 0u))
    {
        g_reset_cause = handoff.reset_cause;
        g_reset_raw = handoff.reset_raw;
        handoff.flags = (uint16_t)(handoff.flags & (uint16_t)(~BOOT_HANDOFF_FLAG_HANDED_OFF));
        CORE_IGNORE_RESULT(bsp_boot_handoff_write(&handoff));
        return;
    }

    g_reset_cause = host_sim_latch_hw_reset(&g_reset_raw);
}

uint32_t bsp_boot_hw_reset_cause(uint32_t *out_raw)
{
    host_latch_reset_once();
    if (out_raw != NULL)
    {
        *out_raw = g_reset_raw;
    }
    return g_reset_cause;
}

const char *bsp_clock_desc(void)
{
    return "host monotonic clock";
}

const char *bsp_reset_reason(void)
{
    host_latch_reset_once();
    if (g_reset_cause == BOOT_RESET_NONE)
    {
        return "host process";
    }
    return boot_reset_cause_str(g_reset_cause);
}

bool bsp_peek_fault(bsp_fault_info_t *out_info)
{
    return host_sim_fault_read(out_info, false);
}

bool bsp_last_fault(bsp_fault_info_t *out_info)
{
    return host_sim_fault_read(out_info, true);
}

keel_err_t bsp_watchdog_init(uint32_t timeout_ms)
{
    UNUSED(timeout_ms);
    return KEEL_OK;
}

void bsp_watchdog_kick(void)
{
}

void bsp_emergency_write(const char *data, size_t len)
{
    if ((data != NULL) && (len > 0u))
    {
        (void)fwrite(data, 1u, len, stderr);
        (void)fflush(stderr);
    }
}

CORE_NORETURN void bsp_fatal(keel_err_t err)
{
    host_boot_trap_event_t ev = {
        .kind = HOST_BOOT_TRAP_FATAL,
        .target_fw_id = 0u,
        .cmd = BOOT_CMD_NONE,
        .cmd_arg = 0u,
        .err = err,
    };

    host_sim_dispatch_trap(&ev);
    exit(1);
}

keel_err_t bsp_boot_handoff_read(boot_handoff_t *out_pkt)
{
    uint8_t raw[BOOT_HANDOFF_MAX_SIZE];

    if (out_pkt == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

#if KEEL_MEM_HANDOFF_RAM_SIZE > 0u
    if (!host_sim_handoff_read_raw(raw, KEEL_MEM_HANDOFF_RAM_SIZE))
    {
        return KEEL_ERR_NOT_FOUND;
    }
    if (!boot_handoff_decode_raw(raw, KEEL_MEM_HANDOFF_RAM_SIZE, out_pkt))
    {
        return KEEL_ERR_NOT_FOUND;
    }
    return KEEL_OK;
#else
    UNUSED(raw);
    return KEEL_ERR_NOT_FOUND;
#endif
}

keel_err_t bsp_boot_handoff_write(const boot_handoff_t *pkt)
{
    if (pkt == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

#if KEEL_MEM_HANDOFF_RAM_SIZE > 0u
    boot_handoff_t sealed = *pkt;

    boot_handoff_seal(&sealed);
    host_sim_handoff_write_raw((const uint8_t *)&sealed, sizeof(sealed));
    return KEEL_OK;
#else
    return KEEL_ERR_NOT_SUPPORTED;
#endif
}

bool bsp_boot_token_read(boot_token_t *out_tok)
{
    uint32_t raw = 0u;
    uint32_t raw_inv = 0u;

    if (!host_sim_bpr_read(&raw, &raw_inv))
    {
        return false;
    }
    return boot_token_decode(raw, raw_inv, out_tok);
}

keel_err_t bsp_boot_token_write(const boot_token_t *tok)
{
    uint32_t raw = 0u;

    if (tok == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    raw = boot_token_encode(tok);
    host_sim_bpr_write(raw, ~raw);
    return KEEL_OK;
}

void bsp_boot_token_clear(void)
{
    host_sim_bpr_clear();
}

keel_err_t bsp_boot_slot_inspect(uint16_t fw_id, fw_info_t *out_info)
{
    return host_sim_slot_inspect(fw_id, out_info);
}

void bsp_boot_confirm_image(void)
{
    const fw_info_t *self_info = fw_info_get();
    boot_token_t tok = {
        .target_fw_id = (self_info != NULL) ? (uint8_t)(self_info->fw_id & 0x0Fu) : 0u,
        .mode = (uint8_t)BOOT_TOKEN_MODE_NORMAL,
        .attempts = 0u,
        .flags = BOOT_TOKEN_FLAG_CONFIRMED,
    };

    CORE_IGNORE_RESULT(bsp_boot_token_write(&tok));
}

CORE_NORETURN void bsp_boot_jump(uint16_t fw_id)
{
    host_boot_trap_event_t ev = {
        .kind = HOST_BOOT_TRAP_JUMP,
        .target_fw_id = fw_id,
        .cmd = BOOT_CMD_NONE,
        .cmd_arg = 0u,
        .err = KEEL_OK,
    };

    host_sim_dispatch_trap(&ev);
    exit(0);
}

CORE_NORETURN void bsp_boot_reboot_to(uint16_t target_fw_id, boot_cmd_t cmd, uint32_t cmd_arg)
{
    boot_handoff_t handoff;
    boot_token_t tok = {
        .target_fw_id = (uint8_t)(target_fw_id & 0x0Fu),
        .mode = (cmd == BOOT_CMD_DFU) ? (uint8_t)BOOT_TOKEN_MODE_DFU
                                      : (uint8_t)BOOT_TOKEN_MODE_BOOT_TARGET,
        .attempts = 0u,
        .flags = 0u,
    };
    host_boot_trap_event_t ev = {
        .kind = HOST_BOOT_TRAP_REBOOT,
        .target_fw_id = target_fw_id,
        .cmd = cmd,
        .cmd_arg = cmd_arg,
        .err = KEEL_OK,
    };

    boot_handoff_init(&handoff);
    handoff.req_cmd = (uint16_t)cmd;
    handoff.req_target_id = target_fw_id;
    handoff.cmd_arg = cmd_arg;

    CORE_IGNORE_RESULT(bsp_boot_handoff_write(&handoff));
    CORE_IGNORE_RESULT(bsp_boot_token_write(&tok));
    host_sim_dispatch_trap(&ev);
    exit(0);
}
