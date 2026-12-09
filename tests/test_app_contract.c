#include "bsp/bsp.h"
#include "bsp/bsp_boot.h"
#include "core/err.h"
#include "core/log.h"
#include "core/types.h"
#include "host_port.h"
#include "targets/app/app_common.h"
#include "tests/test_harness.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct
{
    keel_err_t stage1_rc;
    keel_err_t stage2_rc;
    keel_err_t stage3_rc;
    bool inject_fault;
    uint32_t diag_lines;
    uint32_t confirm_calls;
} fake_bsp_cfg_t;

static fake_bsp_cfg_t g_fake = {
    .stage1_rc = KEEL_OK,
    .stage2_rc = KEEL_OK,
    .stage3_rc = KEEL_OK,
    .inject_fault = false,
    .diag_lines = 0u,
    .confirm_calls = 0u,
};

static void fake_log_sink(const char *data, size_t len, const void *ctx)
{
    UNUSED(data);
    UNUSED(len);
    UNUSED(ctx);
    g_fake.diag_lines++;
}

keel_err_t bsp_stage1_early_init(void)
{
    if (g_fake.stage1_rc != KEEL_OK)
    {
        return g_fake.stage1_rc;
    }
    return host_time_init();
}

keel_err_t bsp_stage2_diag_init(void)
{
    if (g_fake.stage2_rc != KEEL_OK)
    {
        return g_fake.stage2_rc;
    }
    log_init(fake_log_sink, NULL, NULL);
    log_set_level(LOG_LEVEL_INFO);
    return KEEL_OK;
}

keel_err_t bsp_stage3_device_init(void)
{
    return g_fake.stage3_rc;
}

const char *bsp_clock_desc(void)
{
    return "fake clock";
}

const char *bsp_reset_reason(void)
{
    return "fake reset";
}

bool bsp_last_fault(bsp_fault_info_t *out_info)
{
    if (!g_fake.inject_fault)
    {
        return false;
    }
    g_fake.inject_fault = false;
    if (out_info != NULL)
    {
        out_info->type = BSP_FAULT_EXCEPTION;
        out_info->owner_fw_id = 2u;
        out_info->pc = 0x08001234u;
        out_info->ra = 0x08001000u;
        out_info->sp = 0x200007C0u;
        out_info->status = 0x01000000u;
        out_info->aux[0] = 0x00010000u;
        out_info->aux[1] = 0x40000000u;
        out_info->aux[2] = 0u;
        out_info->aux[3] = 0u;
        out_info->aux_desc = "mock_cause/mock_addr";
        out_info->err = KEEL_ERR_FAIL;
    }
    return true;
}

void bsp_boot_confirm_image(void)
{
    g_fake.confirm_calls++;
}

void bsp_emergency_write(const char *data, size_t len)
{
    UNUSED(data);
    UNUSED(len);
}

CORE_NORETURN void bsp_fatal(keel_err_t err)
{
    UNUSED(err);
    abort();
}

int main(void)
{
    /* 1. Stage 1 failure propagates cleanly */
    g_fake.stage1_rc = KEEL_ERR_TIMEOUT;
    TEST_ASSERT_ERR(app_boot_stages_1_to_3(), KEEL_ERR_TIMEOUT);
    TEST_ASSERT_EQ_U32(g_fake.confirm_calls, 0u);
    g_fake.stage1_rc = KEEL_OK;

    /* 2. Stage 2 failure propagates cleanly */
    g_fake.stage2_rc = KEEL_ERR_IO;
    TEST_ASSERT_ERR(app_boot_stages_1_to_3(), KEEL_ERR_IO);
    TEST_ASSERT_EQ_U32(g_fake.confirm_calls, 0u);
    g_fake.stage2_rc = KEEL_OK;

    /* 3. Stage 3 failure propagates cleanly after logging Stage 1-2 & prev fault */
    g_fake.stage3_rc = KEEL_ERR_BUSY;
    g_fake.inject_fault = true;
    g_fake.diag_lines = 0u;
    TEST_ASSERT_ERR(app_boot_stages_1_to_3(), KEEL_ERR_BUSY);
    TEST_ASSERT(!g_fake.inject_fault);
    TEST_ASSERT(g_fake.diag_lines >= 6u);
    TEST_ASSERT_EQ_U32(g_fake.confirm_calls, 0u);
    g_fake.stage3_rc = KEEL_OK;

    /* 4. Full Stage 1-3 boot succeeds cleanly and confirms image */
    g_fake.diag_lines = 0u;
    TEST_ASSERT_ERR(app_boot_stages_1_to_3(), KEEL_OK);
    TEST_ASSERT(g_fake.diag_lines >= 6u);
    TEST_ASSERT_EQ_U32(g_fake.confirm_calls, 1u);

    (void)printf("App boot contract tests passed.\n");
    return 0;
}
