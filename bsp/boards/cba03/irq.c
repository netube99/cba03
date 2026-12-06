#include "bsp/boards/cba03/irq.h"

#include "n32h47x_48x.h"

#define FAULT_MAGIC 0xFA017C3Au

typedef struct
{
    uint32_t magic;
    uint32_t magic_inv;
    bsp_fault_info_t info;
    uint32_t crc;
} fault_record_t;

/* Reason: linker script symbols */
extern uint32_t
    _sram_start; /* NOLINT(cert-dcl37-c,readability-identifier-naming) */
extern uint32_t
    _sram_end; /* NOLINT(cert-dcl37-c,readability-identifier-naming) */

static fault_record_t g_fault_rec CORE_SECTION(".noinit");
static bool g_has_last_fault = false;
static bsp_fault_info_t g_last_fault = {0};

static uint32_t fnv_u32(uint32_t acc, uint32_t val)
{
    acc ^= val;
    acc *= 0x01000193u;
    return acc;
}

static uint32_t fault_checksum(const bsp_fault_info_t *info)
{
    uint32_t acc = 0x811C9DC5u;
    acc = fnv_u32(acc, (uint32_t)info->type);
    acc = fnv_u32(acc, info->pc);
    acc = fnv_u32(acc, info->lr);
    acc = fnv_u32(acc, info->psr);
    acc = fnv_u32(acc, info->sp);
    acc = fnv_u32(acc, info->cfsr);
    acc = fnv_u32(acc, info->hfsr);
    acc = fnv_u32(acc, info->mmfar);
    acc = fnv_u32(acc, info->bfar);
    acc = fnv_u32(acc, (uint32_t)info->err);
    return acc;
}

static void save_and_reset(const bsp_fault_info_t *info)
{
    /* Immediately cut power stage gates before anything else. */
    bsp_motor_stop();

    g_fault_rec.info = *info;
    g_fault_rec.crc = fault_checksum(info);
    g_fault_rec.magic = FAULT_MAGIC;
    g_fault_rec.magic_inv = ~FAULT_MAGIC;
    __DSB();
    NVIC_SystemReset();
    for (;;)
    {
        __NOP();
    }
}

void cba03_fault_init(void)
{
    if ((g_fault_rec.magic == FAULT_MAGIC) &&
        (g_fault_rec.magic_inv == ~FAULT_MAGIC) &&
        (g_fault_rec.crc == fault_checksum(&g_fault_rec.info)))
    {
        g_last_fault = g_fault_rec.info;
        g_has_last_fault = true;
    }
    else
    {
        g_has_last_fault = false;
    }

    g_fault_rec.magic = 0u;
    g_fault_rec.magic_inv = 0u;
}

bool cba03_fault_take_last(bsp_fault_info_t *out_info)
{
    if (!g_has_last_fault)
    {
        return false;
    }

    if (out_info != NULL)
    {
        *out_info = g_last_fault;
    }
    g_has_last_fault = false;
    return true;
}

/* Reason: called from naked HardFault_Handler assembly */
void cba03_hardfault_c(const uint32_t *frame);
CORE_USED void cba03_hardfault_c(const uint32_t *frame)
{
    bsp_fault_info_t info = {0};
    info.type = BSP_FAULT_HARDFAULT;
    info.sp = (uint32_t)(uintptr_t)frame;
    info.cfsr = SCB->CFSR;
    info.hfsr = SCB->HFSR;
    info.mmfar = SCB->MMFAR;
    info.bfar = SCB->BFAR;

    uintptr_t addr = (uintptr_t)frame;
    uintptr_t lo = (uintptr_t)&_sram_start;
    uintptr_t hi = (uintptr_t)&_sram_end;
    if ((addr >= lo) && ((addr + (8u * sizeof(uint32_t))) <= hi))
    {
        info.lr = frame[5];
        info.pc = frame[6];
        info.psr = frame[7];
    }

    save_and_reset(&info);
}

/* Reason: CMSIS fixed vector name + naked asm required to capture active SP */
void HardFault_Handler(void); /* NOLINT(readability-identifier-naming) */
__attribute__((naked)) void
HardFault_Handler(void) /* NOLINT(readability-identifier-naming) */
{
    __asm volatile("tst lr, #4                 \n"
                   "ite eq                     \n"
                   "mrseq r0, msp              \n"
                   "mrsne r0, psp              \n"
                   "mrs r1, msp                \n"
                   "ldr r2, =_sstack           \n"
                   "adds r2, r2, #96           \n"
                   "cmp r1, r2                 \n"
                   "blo 1f                     \n"
                   "ldr r2, =_estack           \n"
                   "cmp r1, r2                 \n"
                   "bls 2f                     \n"
                   "1:                         \n"
                   "ldr r2, =_estack           \n"
                   "msr msp, r2                \n"
                   "2:                         \n"
                   "b cba03_hardfault_c        \n");
}

/* Reason: CMSIS fixed vector name */
void NMI_Handler(void); /* NOLINT(readability-identifier-naming) */
void NMI_Handler(void)  /* NOLINT(readability-identifier-naming) */
{
    bsp_fault_info_t info = {0};
    info.type = BSP_FAULT_NMI;
    save_and_reset(&info);
}

CORE_NORETURN void bsp_fatal(keel_err_t err)
{
    __disable_irq();
    bsp_fault_info_t info = {0};
    info.type = BSP_FAULT_FATAL;
    info.lr = (uint32_t)(uintptr_t)__builtin_return_address(0);
    info.err = err;
    save_and_reset(&info);
    for (;;)
    {
        __NOP();
    }
}
