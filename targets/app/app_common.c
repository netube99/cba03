#include "targets/app/app_common.h"
#include "bsp/bsp.h"
#include "bsp/bsp_boot.h"

#include "core/assert.h"
#include "core/err.h"
#include "core/fw_info.h"
#include "core/log.h"
#include "core/osal.h"
#include "core/types.h"

#include <stdbool.h>
#include <stddef.h>

static volatile bool g_in_assert = false;

static void app_emergency_log_sink(const char *data, size_t len, const void *ctx)
{
    UNUSED(ctx);
    bsp_emergency_write(data, len);
}

static void app_assert_handler(const char *file, uint32_t line, const char *expr)
{
    (void)osal_irq_save();

    if (g_in_assert)
    {
        bsp_fatal(KEEL_ERR_FAIL);
    }
    g_in_assert = true;

    /* Switch to lockless tick-ISR-free emergency sink to prevent deadlocks */
    log_enter_panic_mode(app_emergency_log_sink, NULL);
    LOG_E(APP_TAG, "ASSERT FAILED: %s (%s:%lu)", expr, file, (unsigned long)line);
    bsp_fatal(KEEL_ERR_FAIL);
}

static void app_print_fw_info(void)
{
    const fw_info_t *info = fw_info_get();

    LOG_I(APP_TAG, "=== Firmware Metadata ===");
    LOG_I(APP_TAG, "Target: %s (fw_id=%u, origin=0x%08lX)", info->target, (unsigned int)info->fw_id,
          (unsigned long)info->image_origin);
    LOG_I(APP_TAG, "Board : %s (rev %s) v%u.%u.%u", info->board, info->board_rev,
          (unsigned int)info->ver_major, (unsigned int)info->ver_minor,
          (unsigned int)info->ver_patch);
    LOG_I(APP_TAG, "Git   : %s%s", info->git_hash, info->git_dirty ? "-dirty" : "");
    LOG_I(APP_TAG, "Build : %s @ %s", info->build_type, info->build_time);
}

static const char *app_fault_type_str(bsp_fault_type_t type)
{
    switch (type)
    {
    case BSP_FAULT_EXCEPTION:
        return "Exception";
    case BSP_FAULT_NMI:
        return "NMI";
    case BSP_FAULT_FATAL:
        return "bsp_fatal";
    case BSP_FAULT_NONE:
    default:
        return "none";
    }
}

keel_err_t app_boot_stages_1_to_3(void)
{
    keel_err_t err = KEEL_OK;
    bsp_fault_info_t fault = {
        .type = BSP_FAULT_NONE,
        .owner_fw_id = 0u,
        .pc = 0u,
        .ra = 0u,
        .sp = 0u,
        .status = 0u,
        .aux = {0u, 0u, 0u, 0u},
        .aux_desc = NULL,
        .err = KEEL_OK,
    };

    core_assert_set_handler(app_assert_handler);

    /* Stage 1: Clock tree, core timebase, early hardware prep */
    err = bsp_stage1_early_init();
    if (err != KEEL_OK)
    {
        return err;
    }

    /* Stage 2: Diagnostic UART/RTT and logging sink */
    err = bsp_stage2_diag_init();
    if (err != KEEL_OK)
    {
        return err;
    }

    LOG_I(APP_TAG, "[Stage 1] Early clock & timebase ready");
    LOG_I(APP_TAG, "[Stage 2] Diagnostic channel ready");
    LOG_I(APP_TAG, "Reset : %s", bsp_reset_reason());
    LOG_I(APP_TAG, "Clock : %s", bsp_clock_desc());
    if (bsp_last_fault(&fault))
    {
        LOG_W(APP_TAG,
              "Prev fault (fw_id=%u): %s pc=0x%08lX ra=0x%08lX sp=0x%08lX sr=0x%08lX err=%s",
              (unsigned int)fault.owner_fw_id, app_fault_type_str(fault.type),
              (unsigned long)fault.pc, (unsigned long)fault.ra, (unsigned long)fault.sp,
              (unsigned long)fault.status, keel_err_str(fault.err));
        if ((fault.aux[0] != 0u) || (fault.aux[1] != 0u) || (fault.aux[2] != 0u) ||
            (fault.aux[3] != 0u))
        {
            LOG_W(APP_TAG, "Fault aux (%s): 0x%08lX 0x%08lX 0x%08lX 0x%08lX",
                  (fault.aux_desc != NULL) ? fault.aux_desc : "raw", (unsigned long)fault.aux[0],
                  (unsigned long)fault.aux[1], (unsigned long)fault.aux[2],
                  (unsigned long)fault.aux[3]);
        }
    }
    app_print_fw_info();

    /* Stage 3: Board/external devices & self-check */
    err = bsp_stage3_device_init();
    if (err != KEEL_OK)
    {
        LOG_E(APP_TAG, "[Stage 3] Board device init failed: %s", keel_err_str(err));
        return err;
    }
    LOG_I(APP_TAG, "[Stage 3] Board devices ready");
    bsp_boot_confirm_image();

    return KEEL_OK;
}
