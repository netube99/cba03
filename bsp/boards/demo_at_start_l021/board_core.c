#include "bsp/bsp.h"
#include "bsp/bsp_boot.h"
#include "board_internal.h"
#include "cortex_m.h"
#include "keel_memory_map.h"
#include "mcu_port.h"

#include "core/boot_handoff.h"
#include "core/fw_info.h"
#include "core/types.h"

#include <string.h>

#if KEEL_MEM_HANDOFF_RAM_SIZE > 0u
static uint8_t g_ram_handoff[KEEL_MEM_HANDOFF_RAM_SIZE] CORE_USED CORE_ALIGNED(4)
    CORE_SECTION(".ram_handoff");
#endif

static at32l021_clk_src_t g_clk_src = AT32L021_CLK_SRC_HICK_8MHZ;
static bool g_reset_latched = false;
static uint32_t g_reset_cause = BOOT_RESET_NONE;
static uint32_t g_reset_raw = 0u;
static bool g_wdt_enabled = false;

CORE_WEAK void board_diag_deinit(void)
{
}

CORE_WEAK keel_err_t board_led_init_all(void)
{
    return KEEL_OK;
}

CORE_WEAK drv_led_t *bsp_heartbeat_led(void)
{
    return NULL;
}

CORE_WEAK void bsp_emergency_write(const char *data, size_t len)
{
    UNUSED(data);
    UNUSED(len);
}

static uint32_t normalize_hw_reset(uint32_t crm_ctrlsts, bool standby_flag)
{
    uint32_t cause = BOOT_RESET_NONE;

    if (standby_flag)
    {
        cause |= BOOT_RESET_STANDBY;
    }
    if ((crm_ctrlsts & (1u << 29u)) != 0u)
    {
        cause |= BOOT_RESET_WDT;
    }
    if ((crm_ctrlsts & (1u << 30u)) != 0u)
    {
        cause |= BOOT_RESET_WWDT;
    }
    if ((crm_ctrlsts & (1u << 28u)) != 0u)
    {
        cause |= BOOT_RESET_SW;
    }
    if ((crm_ctrlsts & (1u << 27u)) != 0u)
    {
        cause |= BOOT_RESET_POR;
    }
    if ((crm_ctrlsts & (1u << 26u)) != 0u)
    {
        cause |= BOOT_RESET_PIN;
    }
    if ((crm_ctrlsts & (1u << 31u)) != 0u)
    {
        cause |= BOOT_RESET_LOW_PWR;
    }
    return cause;
}

static void latch_reset_once(void)
{
    boot_handoff_t handoff;
    const fw_info_t *self_info = fw_info_get();
    bool is_boot = (self_info != NULL) && (self_info->fw_id == FW_ID_BOOT);
    bool standby_flag = false;

    if (g_reset_latched)
    {
        return;
    }
    g_reset_latched = true;

    /* If launched by Boot, inherit latched reset reason and clear one-shot flag */
    if (!is_boot && (bsp_boot_handoff_read(&handoff) == KEEL_OK) &&
        ((handoff.flags & BOOT_HANDOFF_FLAG_HANDED_OFF) != 0u))
    {
        g_reset_cause = handoff.reset_cause;
        g_reset_raw = handoff.reset_raw;
        handoff.flags = (uint16_t)(handoff.flags & (uint16_t)(~BOOT_HANDOFF_FLAG_HANDED_OFF));
        CORE_IGNORE_RESULT(bsp_boot_handoff_write(&handoff));
        return;
    }

    crm_periph_clock_enable(CRM_PWC_PERIPH_CLOCK, TRUE);
    standby_flag = (pwc_flag_get(PWC_STANDBY_FLAG) != RESET);
    if (standby_flag)
    {
        pwc_flag_clear(PWC_STANDBY_FLAG);
    }

    g_reset_raw = CRM->ctrlsts;
    CRM->ctrlsts_bit.rstfc = TRUE;
    g_reset_cause = normalize_hw_reset(g_reset_raw, standby_flag);
}

uint32_t bsp_boot_hw_reset_cause(uint32_t *out_raw)
{
    latch_reset_once();
    if (out_raw != NULL)
    {
        *out_raw = g_reset_raw;
    }
    return g_reset_cause;
}

keel_err_t board_clock_init_80mhz(void)
{
    latch_reset_once();
    return at32l021_port_clock_init_80mhz(&g_clk_src);
}

const char *bsp_clock_desc(void)
{
    if (g_clk_src == AT32L021_CLK_SRC_HICK_8MHZ)
    {
        return "HICK 8MHz (reset default)";
    }
    if (g_clk_src == AT32L021_CLK_SRC_HICK_FALLBACK)
    {
        return "HICK/2 4MHz -> PLL 80MHz (HEXT fallback)";
    }
    return "HEXT 8MHz -> PLL 80MHz";
}

const char *bsp_reset_reason(void)
{
    latch_reset_once();
    return boot_reset_cause_str(g_reset_cause);
}

keel_err_t bsp_watchdog_init(uint32_t timeout_ms)
{
    uint32_t reload = 0u;

    if (timeout_ms == 0u)
    {
        return KEEL_OK;
    }

    /* ~40 kHz LICK / 64 = 625 ticks/s */
    reload = (timeout_ms * 625u) / 1000u;
    if (reload < 1u)
    {
        reload = 1u;
    }
    if (reload > 4095u)
    {
        reload = 4095u;
    }

    wdt_register_write_enable(TRUE);
    wdt_divider_set(WDT_CLK_DIV_64);
    wdt_reload_value_set((uint16_t)reload);
    wdt_counter_reload();
    wdt_enable();
    g_wdt_enabled = true;
    return KEEL_OK;
}

void bsp_watchdog_kick(void)
{
    if (g_wdt_enabled)
    {
        wdt_counter_reload();
    }
}

keel_err_t bsp_boot_handoff_read(boot_handoff_t *out_pkt)
{
    if (out_pkt == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

#if KEEL_MEM_HANDOFF_RAM_SIZE > 0u
    if (!boot_handoff_decode_raw(g_ram_handoff, sizeof(g_ram_handoff), out_pkt))
    {
        return KEEL_ERR_NOT_FOUND;
    }
    return KEEL_OK;
#else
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
    (void)memcpy(g_ram_handoff, &sealed, sizeof(sealed));
#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    SCB_CleanDCache_by_Addr((uint32_t *)(uintptr_t)g_ram_handoff, (int32_t)sizeof(g_ram_handoff));
#endif
    __DSB();
    return KEEL_OK;
#else
    return KEEL_ERR_NOT_SUPPORTED;
#endif
}

bool bsp_boot_token_read(boot_token_t *out_tok)
{
    return at32l021_backup_token_read(out_tok);
}

keel_err_t bsp_boot_token_write(const boot_token_t *tok)
{
    if (tok == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    at32l021_backup_token_write(tok);
    return KEEL_OK;
}

void bsp_boot_token_clear(void)
{
    at32l021_backup_token_clear();
}

static bool slot_bounds_for_fw_id(uint16_t fw_id, uint32_t *out_origin, uint32_t *out_size)
{
    if (fw_id == FW_ID_BOOT)
    {
        *out_origin = KEEL_MEM_SLOT_BOOT_ORIGIN;
        *out_size = KEEL_MEM_SLOT_BOOT_SIZE;
        return true;
    }
    if (fw_id == FW_ID_APP)
    {
        *out_origin = KEEL_MEM_SLOT_APP_ORIGIN;
        *out_size = KEEL_MEM_SLOT_APP_SIZE;
        return true;
    }
    return false;
}

keel_err_t bsp_boot_slot_inspect(uint16_t fw_id, fw_info_t *out_info)
{
    uint32_t slot_origin = 0u;
    uint32_t slot_size = 0u;
    uint32_t initial_sp = 0u;
    uint32_t reset_handler = 0u;
    uint32_t usable_ram_end = KEEL_MEM_PHYS_RAM_ORIGIN + KEEL_MEM_USABLE_RAM_SIZE;
    fw_info_t info;

    if (!slot_bounds_for_fw_id(fw_id, &slot_origin, &slot_size))
    {
        return KEEL_ERR_NOT_FOUND;
    }
    if (((slot_origin & (KEEL_MEM_VTOR_ALIGN - 1u)) != 0u) ||
        (slot_size <= KEEL_MEM_FW_INFO_OFFSET))
    {
        return KEEL_ERR_FAIL;
    }

    (void)memcpy(&initial_sp, (const void *)(uintptr_t)slot_origin, sizeof(initial_sp));
    (void)memcpy(&reset_handler, (const void *)(uintptr_t)(slot_origin + 4u),
                 sizeof(reset_handler));

    if ((initial_sp <= KEEL_MEM_PHYS_RAM_ORIGIN) || (initial_sp > usable_ram_end) ||
        ((initial_sp & 7u) != 0u))
    {
        return KEEL_ERR_FAIL;
    }
    if (((reset_handler & 1u) == 0u) || (reset_handler < slot_origin) ||
        (reset_handler >= (slot_origin + slot_size)))
    {
        return KEEL_ERR_FAIL;
    }

    if (!fw_info_decode_raw((const uint8_t *)(uintptr_t)(slot_origin + KEEL_MEM_FW_INFO_OFFSET),
                            (size_t)(slot_size - KEEL_MEM_FW_INFO_OFFSET), &info))
    {
        return KEEL_ERR_FAIL;
    }
    if ((info.fw_id != fw_id) || (info.image_origin != slot_origin))
    {
        return KEEL_ERR_FAIL;
    }

    if (out_info != NULL)
    {
        *out_info = info;
    }
    return KEEL_OK;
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

    at32l021_backup_token_write(&tok);
}

CORE_NORETURN void bsp_boot_jump(uint16_t fw_id)
{
    uint32_t slot_origin = 0u;
    uint32_t slot_size = 0u;

    if (!slot_bounds_for_fw_id(fw_id, &slot_origin, &slot_size))
    {
        bsp_fatal(KEEL_ERR_NOT_FOUND);
    }

    board_diag_deinit();
    bsp_watchdog_kick();
    cortex_m_systick_deinit();
    at32l021_port_clock_deinit_hick();
    cortex_m_jump_to_image(slot_origin);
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

    boot_handoff_init(&handoff);
    handoff.req_cmd = (uint16_t)cmd;
    handoff.req_target_id = target_fw_id;
    handoff.cmd_arg = cmd_arg;

    CORE_IGNORE_RESULT(bsp_boot_handoff_write(&handoff));
    at32l021_backup_token_write(&tok);
    board_diag_deinit();
    bsp_watchdog_kick();
    __DSB();
    NVIC_SystemReset();
    for (;;)
    {
        __WFI();
    }
}
