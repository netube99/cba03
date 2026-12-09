#include "bsp/bsp.h"
#include "bsp/bsp_boot.h"
#include "core/boot_handoff.h"
#include "core/entry.h"
#include "core/fw_info.h"
#include "core/types.h"
#include "host_port.h"
#include "tests/test_harness.h"

#include <setjmp.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_FW_ID_APP2 3u

typedef struct
{
    jmp_buf env;
    host_boot_trap_event_t last_ev;
    uint32_t trap_hits;
} boot_test_trap_t;

static boot_test_trap_t g_trap;

static void boot_test_trap_cb(const host_boot_trap_event_t *ev, void *ctx)
{
    boot_test_trap_t *t = (boot_test_trap_t *)ctx;

    TEST_ASSERT(t != NULL);
    TEST_ASSERT(ev != NULL);
    t->last_ev = *ev;
    t->trap_hits++;
    longjmp(t->env, 1);
}

static void run_boot_once(void)
{
    g_trap.trap_hits = 0u;
    host_sim_set_boot_trap(boot_test_trap_cb, &g_trap);
    if (setjmp(g_trap.env) == 0)
    {
        (void)keel_target_run(1u);
        TEST_ASSERT(false); /* Boot must jump or fatal, never return */
    }
    TEST_ASSERT_EQ_U32(g_trap.trap_hits, 1u);
}

static void install_slot(uint16_t fw_id, const char *name, uint32_t origin)
{
    fw_info_t info;

    (void)memset(&info, 0, sizeof(info));
    info.magic = FW_INFO_MAGIC;
    info.abi_major = FW_INFO_ABI_MAJOR;
    info.struct_size = (uint16_t)sizeof(fw_info_t);
    info.fw_id = fw_id;
    info.flags = 0u;
    info.image_origin = origin;
    info.ver_major = 1u;
    info.ver_minor = 0u;
    info.ver_patch = 0u;
    (void)memcpy(info.target, name, strlen(name) + 1u);
    host_sim_set_slot_image(fw_id, true, &info);
}

static void test_cold_por_handoff(void)
{
    boot_handoff_t handoff;

    host_sim_retention_reset_all();
    host_sim_trigger_reset(BOOT_RESET_POR);

    run_boot_once();

    TEST_ASSERT(g_trap.last_ev.kind == HOST_BOOT_TRAP_JUMP);
    TEST_ASSERT_EQ_U32(g_trap.last_ev.target_fw_id, FW_ID_APP);

    TEST_ASSERT_ERR(bsp_boot_handoff_read(&handoff), KEEL_OK);
    TEST_ASSERT((handoff.flags & BOOT_HANDOFF_FLAG_HANDED_OFF) != 0u);
    TEST_ASSERT((handoff.reset_cause & BOOT_RESET_POR) != 0u);
    TEST_ASSERT_EQ_U32(handoff.active_fw_id, FW_ID_APP);
    TEST_ASSERT_EQ_U32(handoff.boot_ver_major, 1u);
    TEST_ASSERT((handoff.boot_caps & BOOT_CAP_MULTI_SLOT) != 0u);
    TEST_ASSERT((handoff.boot_caps & BOOT_CAP_FAST_WAKEUP) != 0u);
    TEST_ASSERT((handoff.boot_caps & BOOT_CAP_ROLLBACK) != 0u);
}

static void test_standby_fast_wakeup_with_poisoned_sram(void)
{
    boot_handoff_t handoff;
    boot_token_t wake_tok = {
        .target_fw_id = (uint8_t)TEST_FW_ID_APP2,
        .mode = (uint8_t)BOOT_TOKEN_MODE_STANDBY_FAST,
        .attempts = 0u,
        .flags = BOOT_TOKEN_FLAG_CONFIRMED,
    };

    host_sim_retention_reset_all();
    install_slot(TEST_FW_ID_APP2, "app2", 0x08020000u);

    /* App2 writes Tier-1 token before entering Standby; Standby poisons all SRAM with 0xA5 */
    TEST_ASSERT_ERR(bsp_boot_token_write(&wake_tok), KEEL_OK);
    host_sim_trigger_reset(BOOT_RESET_STANDBY);
    TEST_ASSERT_ERR(bsp_boot_handoff_read(&handoff), KEEL_ERR_NOT_FOUND);

    run_boot_once();

    TEST_ASSERT(g_trap.last_ev.kind == HOST_BOOT_TRAP_JUMP);
    TEST_ASSERT_EQ_U32(g_trap.last_ev.target_fw_id, TEST_FW_ID_APP2);

    TEST_ASSERT_ERR(bsp_boot_handoff_read(&handoff), KEEL_OK);
    TEST_ASSERT((handoff.reset_cause & BOOT_RESET_STANDBY) != 0u);
    TEST_ASSERT_EQ_U32(handoff.active_fw_id, TEST_FW_ID_APP2);
}

static void test_fault_preserved_across_boot(void)
{
    bsp_fault_info_t injected = {
        .type = BSP_FAULT_EXCEPTION,
        .owner_fw_id = FW_ID_APP,
        .pc = 0x08005555u,
        .ra = 0x08004444u,
        .sp = 0x20001000u,
        .status = 0x01000000u,
        .aux = {0u, 0u, 0u, 0u},
        .aux_desc = NULL,
        .err = KEEL_ERR_FAIL,
    };
    bsp_fault_info_t readback;

    host_sim_retention_reset_all();
    host_sim_inject_fault(&injected);
    host_sim_trigger_reset(BOOT_RESET_SW);

    run_boot_once();
    TEST_ASSERT(g_trap.last_ev.kind == HOST_BOOT_TRAP_JUMP);

    /* Boot MUST NOT clear RAM_FAULT; App must still retrieve its own crash record */
    TEST_ASSERT(bsp_last_fault(&readback));
    TEST_ASSERT(readback.type == BSP_FAULT_EXCEPTION);
    TEST_ASSERT_EQ_U32(readback.owner_fw_id, FW_ID_APP);
    TEST_ASSERT_EQ_U32(readback.pc, 0x08005555u);
    TEST_ASSERT(!bsp_last_fault(&readback));
}

static void test_unconfirmed_multi_app_rollback(void)
{
    boot_token_t switch_tok = {
        .target_fw_id = (uint8_t)TEST_FW_ID_APP2,
        .mode = (uint8_t)BOOT_TOKEN_MODE_BOOT_TARGET,
        .attempts = 0u,
        .flags = 0u,
    };

    host_sim_retention_reset_all();
    install_slot(TEST_FW_ID_APP2, "app2", 0x08020000u);
    TEST_ASSERT_ERR(bsp_boot_token_write(&switch_tok), KEEL_OK);

    /* 3 consecutive resets without App2 calling bsp_boot_confirm_image() */
    for (uint32_t i = 0u; i < 3u; i++)
    {
        host_sim_trigger_reset(BOOT_RESET_WDT);
        run_boot_once();
        TEST_ASSERT(g_trap.last_ev.kind == HOST_BOOT_TRAP_JUMP);
        TEST_ASSERT_EQ_U32(g_trap.last_ev.target_fw_id, TEST_FW_ID_APP2);
    }

    /* 4th reset triggers automatic rollback to primary FW_ID_APP */
    host_sim_trigger_reset(BOOT_RESET_WDT);
    run_boot_once();
    TEST_ASSERT(g_trap.last_ev.kind == HOST_BOOT_TRAP_JUMP);
    TEST_ASSERT_EQ_U32(g_trap.last_ev.target_fw_id, FW_ID_APP);
}

static void test_corrupt_primary_slot_triggers_fatal(void)
{
    host_sim_retention_reset_all();
    host_sim_set_slot_image(FW_ID_APP, false, NULL);
    host_sim_trigger_reset(BOOT_RESET_POR);

    run_boot_once();
    TEST_ASSERT(g_trap.last_ev.kind == HOST_BOOT_TRAP_FATAL);
    TEST_ASSERT_ERR(g_trap.last_ev.err, KEEL_ERR_FAIL);
}

static void test_reset_latch_idempotent_across_epochs(void)
{
    uint32_t raw1 = 0u;
    uint32_t raw2 = 0u;

    host_sim_retention_reset_all();
    host_sim_trigger_reset(BOOT_RESET_WDT);
    TEST_ASSERT_EQ_U32(bsp_boot_hw_reset_cause(&raw1), BOOT_RESET_WDT);
    TEST_ASSERT_EQ_U32(raw1, BOOT_RESET_WDT);
    /* Second read in the same boot epoch must preserve both cause and raw snapshot */
    TEST_ASSERT_EQ_U32(bsp_boot_hw_reset_cause(&raw2), BOOT_RESET_WDT);
    TEST_ASSERT_EQ_U32(raw2, BOOT_RESET_WDT);
    TEST_ASSERT(strcmp(bsp_reset_reason(), "WDT") == 0);

    /* Next simulated reset advances epoch so latch refreshes cleanly */
    host_sim_trigger_reset(BOOT_RESET_SW);
    TEST_ASSERT(strcmp(bsp_reset_reason(), "SW") == 0);
    TEST_ASSERT_EQ_U32(bsp_boot_hw_reset_cause(&raw2), BOOT_RESET_SW);
    TEST_ASSERT_EQ_U32(raw2, BOOT_RESET_SW);
}

int main(void)
{
    test_cold_por_handoff();
    test_standby_fast_wakeup_with_poisoned_sram();
    test_fault_preserved_across_boot();
    test_unconfirmed_multi_app_rollback();
    test_corrupt_primary_slot_triggers_fatal();
    test_reset_latch_idempotent_across_epochs();
    (void)printf("Boot lifecycle tests passed.\n");
    return 0;
}
