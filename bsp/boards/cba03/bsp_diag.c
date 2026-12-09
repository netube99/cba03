#include "bsp/bsp.h"
#include "bsp/mcu/n32h473/mcu_port.h"

#include "core/log.h"
#include "core/osal.h"
#include "core/types.h"

#ifndef BOARD_DIAG_USE_UART
#define BOARD_DIAG_USE_UART 1
#endif

#ifndef BOARD_DIAG_USE_RTT
#define BOARD_DIAG_USE_RTT 0
#endif

#if BOARD_DIAG_USE_RTT
#include "segger_rtt_sink.h"
#endif

#if BOARD_DIAG_USE_UART
static bool g_diag_uart_active = false;

static void board_log_uart_sink(const char *data, size_t len, const void *ctx)
{
    UNUSED(ctx);
    n32h473_uart3_write(data, len);
}
#endif

#if BOARD_DIAG_USE_UART && BOARD_DIAG_USE_RTT
static void board_log_both_sink(const char *data, size_t len, const void *ctx)
{
    board_log_uart_sink(data, len, ctx);
    bsp_rtt_log_sink(data, len, NULL);
}
#endif

keel_err_t bsp_stage2_diag_init(void)
{
#if BOARD_DIAG_USE_UART
    keel_err_t err = n32h473_uart3_init(115200u);
    if (err != KEEL_OK)
    {
        return err;
    }
    g_diag_uart_active = true;
#endif

#if BOARD_DIAG_USE_RTT
    bsp_rtt_init();
#endif

#if BOARD_DIAG_USE_UART && BOARD_DIAG_USE_RTT
    log_init(board_log_both_sink, NULL, osal_get_tick_ms);
#elif BOARD_DIAG_USE_RTT
    log_init(bsp_rtt_log_sink, NULL, osal_get_tick_ms);
#else
    log_init(board_log_uart_sink, NULL, osal_get_tick_ms);
#endif

    log_set_level(LOG_LEVEL_INFO);
    return KEEL_OK;
}

void bsp_emergency_write(const char *data, size_t len)
{
#if BOARD_DIAG_USE_UART
    if (g_diag_uart_active)
    {
        n32h473_uart3_emergency_write(data, len);
    }
#endif
#if BOARD_DIAG_USE_RTT
    bsp_rtt_log_sink(data, len, NULL);
#endif
#if !BOARD_DIAG_USE_UART && !BOARD_DIAG_USE_RTT
    UNUSED(data);
    UNUSED(len);
#endif
}
