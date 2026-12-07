#ifndef KEEL_CMSIS_HEADER
#error "Define KEEL_CMSIS_HEADER via keel_mcu_add_cortex_m() before compiling cortex_m_fault.c"
#endif

#include KEEL_CMSIS_HEADER
#include "bsp/bsp.h"
#include "cortex_m.h"
#include "core/types.h"

#include <stddef.h>

#define FAULT_MAGIC 0xFA170004u

/* Reason: linker script SRAM boundary symbols */
/* NOLINTBEGIN(cert-dcl37-c,readability-identifier-naming) */
extern uint8_t _sram_start[];
extern uint8_t _sram_end[];
/* NOLINTEND(cert-dcl37-c,readability-identifier-naming) */

typedef struct
{
    uint32_t magic;
    uint32_t magic_inv;
    uint32_t type;
    uint32_t pc;
    uint32_t lr;
    uint32_t psr;
    uint32_t sp;
    uint32_t cfsr;
    uint32_t hfsr;
    uint32_t mmfar;
    uint32_t bfar;
    int32_t err;
    uint32_t crc32;
} fault_record_t;

static fault_record_t g_fault_rec CORE_SECTION(".noinit");

void cortex_m_hardfault_save(const uint32_t *frame);

CORE_WEAK void bsp_fault_emergency_hook(void)
{
}

static uint32_t fault_crc32(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;

    for (size_t i = 0u; i < len; i++)
    {
        crc ^= (uint32_t)data[i];
        for (uint32_t bit = 0u; bit < 8u; bit++)
        {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static void fault_finalize_and_flush(void)
{
    g_fault_rec.magic = FAULT_MAGIC;
    g_fault_rec.magic_inv = ~FAULT_MAGIC;
    g_fault_rec.crc32 = fault_crc32((const uint8_t *)&g_fault_rec, offsetof(fault_record_t, crc32));

#if defined(__DCACHE_PRESENT) && (__DCACHE_PRESENT == 1U)
    SCB_CleanDCache_by_Addr((uint32_t *)&g_fault_rec, (int32_t)sizeof(g_fault_rec));
#endif
    __DSB();
}

static void fault_capture_scb_regs(void)
{
#if defined(__CORTEX_M) && (__CORTEX_M >= 3U)
    g_fault_rec.cfsr = SCB->CFSR;
    g_fault_rec.hfsr = SCB->HFSR;
    g_fault_rec.mmfar = SCB->MMFAR;
    g_fault_rec.bfar = SCB->BFAR;
#else
    g_fault_rec.cfsr = 0u;
    g_fault_rec.hfsr = 0u;
    g_fault_rec.mmfar = 0u;
    g_fault_rec.bfar = 0u;
#endif
}

void NMI_Handler(void)
{
    bsp_fault_emergency_hook();
    g_fault_rec.type = (uint32_t)BSP_FAULT_NMI;
    g_fault_rec.pc = 0u;
    g_fault_rec.lr = 0u;
    g_fault_rec.psr = 0u;
    g_fault_rec.sp = __get_MSP();
    g_fault_rec.err = (int32_t)KEEL_ERR_FAIL;
    fault_capture_scb_regs();
    fault_finalize_and_flush();
    NVIC_SystemReset();
}

CORE_USED void cortex_m_hardfault_save(const uint32_t *frame)
{
    uintptr_t addr = (uintptr_t)frame;
    uintptr_t sram_start = (uintptr_t)_sram_start;
    uintptr_t sram_end = (uintptr_t)_sram_end;

    bsp_fault_emergency_hook();
    g_fault_rec.type = (uint32_t)BSP_FAULT_EXCEPTION;
    g_fault_rec.sp = (uint32_t)addr;
    g_fault_rec.err = (int32_t)KEEL_ERR_FAIL;
    fault_capture_scb_regs();

    if ((sram_end >= (sram_start + 32u)) && (addr >= sram_start) && (addr <= (sram_end - 32u)) &&
        ((addr & 3u) == 0u))
    {
        g_fault_rec.lr = frame[5];
        g_fault_rec.pc = frame[6];
        g_fault_rec.psr = frame[7];
    }
    else
    {
        g_fault_rec.lr = 0u;
        g_fault_rec.pc = 0u;
        g_fault_rec.psr = 0u;
    }

    fault_finalize_and_flush();
    NVIC_SystemReset();
}

/* Reason: extract active stack frame (MSP/PSP) across M0..M33; reset MSP only on overflow */
__attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile("movs r0, #4\n"
                   "mov  r1, lr\n"
                   "tst  r0, r1\n"
                   "beq  1f\n"
                   "mrs  r0, psp\n"
                   "b    2f\n"
                   "1:\n"
                   "mrs  r0, msp\n"
                   "2:\n"
                   "mrs  r1, msp\n"
                   "ldr  r2, =_sstack + 96\n"
                   "cmp  r1, r2\n"
                   "blo  3f\n"
                   "ldr  r2, =_estack\n"
                   "cmp  r1, r2\n"
                   "bls  4f\n"
                   "3:\n"
                   "ldr  r2, =_estack\n"
                   "msr  msp, r2\n"
                   "4:\n"
                   "b    cortex_m_hardfault_save\n");
}

#ifndef KEEL_USE_FREERTOS
void SVC_Handler(void)
{
}

void PendSV_Handler(void)
{
}
#endif

bool bsp_last_fault(bsp_fault_info_t *out_info)
{
    uint32_t expected_crc = 0u;

    if ((g_fault_rec.magic != FAULT_MAGIC) || (g_fault_rec.magic_inv != ~FAULT_MAGIC))
    {
        return false;
    }

    expected_crc = fault_crc32((const uint8_t *)&g_fault_rec, offsetof(fault_record_t, crc32));
    if (g_fault_rec.crc32 != expected_crc)
    {
        g_fault_rec.magic = 0u;
        g_fault_rec.magic_inv = 0u;
        return false;
    }

    if (out_info != NULL)
    {
        out_info->type = (bsp_fault_type_t)g_fault_rec.type;
        out_info->pc = g_fault_rec.pc;
        out_info->ra = g_fault_rec.lr;
        out_info->sp = g_fault_rec.sp;
        out_info->status = g_fault_rec.psr;
        out_info->aux[0] = g_fault_rec.cfsr;
        out_info->aux[1] = g_fault_rec.hfsr;
        out_info->aux[2] = g_fault_rec.mmfar;
        out_info->aux[3] = g_fault_rec.bfar;
#if defined(__CORTEX_M) && (__CORTEX_M >= 3U)
        out_info->aux_desc = "cfsr/hfsr/mmfar/bfar";
#else
        out_info->aux_desc = NULL;
#endif
        out_info->err = (keel_err_t)g_fault_rec.err;
    }
    g_fault_rec.magic = 0u;
    g_fault_rec.magic_inv = 0u;
    g_fault_rec.crc32 = 0u;
    return true;
}

CORE_NORETURN void bsp_fatal(keel_err_t err)
{
    uint32_t caller_lr = (uint32_t)(uintptr_t)__builtin_return_address(0);

    __disable_irq();
    bsp_fault_emergency_hook();
    g_fault_rec.type = (uint32_t)BSP_FAULT_FATAL;
    g_fault_rec.pc = 0u;
    g_fault_rec.lr = caller_lr;
    g_fault_rec.psr = 0u;
    g_fault_rec.sp = __get_MSP();
    g_fault_rec.err = (int32_t)err;
    fault_capture_scb_regs();
    fault_finalize_and_flush();
    NVIC_SystemReset();
    for (;;)
    {
        __WFI();
    }
}
