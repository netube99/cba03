#include "bsp/bsp.h"
#include "board_internal.h"
#include "board_rev_cfg.h"
#include "mcu_port.h"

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
static const at32l021_uart_cfg_t g_diag_uart = {
    .usart = BOARD_DIAG_USART,
    .usart_clk = BOARD_DIAG_USART_CLK,
    .tx_port = BOARD_DIAG_TX_PORT,
    .tx_pin = BOARD_DIAG_TX_PIN,
    .tx_pin_source = BOARD_DIAG_TX_PIN_SOURCE,
    .tx_mux = BOARD_DIAG_TX_MUX,
    .tx_gpio_clk = BOARD_DIAG_TX_GPIO_CLK,
    .rx_port = BOARD_DIAG_RX_PORT,
    .rx_pin = BOARD_DIAG_RX_PIN,
    .rx_pin_source = BOARD_DIAG_RX_PIN_SOURCE,
    .rx_mux = BOARD_DIAG_RX_MUX,
    .rx_gpio_clk = BOARD_DIAG_RX_GPIO_CLK,
};

static bool g_diag_uart_active = false;

static void board_log_uart_sink(const char *data, size_t len, const void *ctx)
{
    const at32l021_uart_cfg_t *uart = (const at32l021_uart_cfg_t *)ctx;
    if (uart != NULL)
    {
        if (at32l021_uart_write(uart, (const uint8_t *)data, len, 100u) != KEEL_OK)
        {
            return;
        }
    }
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
    keel_err_t err = at32l021_uart_init(&g_diag_uart, BOARD_DIAG_UART_BAUDRATE);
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
    log_init(board_log_both_sink, &g_diag_uart, osal_get_tick_ms);
#elif BOARD_DIAG_USE_RTT
    log_init(bsp_rtt_log_sink, NULL, osal_get_tick_ms);
#else
    log_init(board_log_uart_sink, &g_diag_uart, osal_get_tick_ms);
#endif

    log_set_level(LOG_LEVEL_INFO);
    return KEEL_OK;
}

void board_diag_deinit(void)
{
#if BOARD_DIAG_USE_UART
    if (g_diag_uart_active)
    {
        at32l021_uart_deinit(&g_diag_uart);
        g_diag_uart_active = false;
    }
#endif
}

void bsp_emergency_write(const char *data, size_t len)
{
#if BOARD_DIAG_USE_UART
    if (g_diag_uart_active)
    {
        at32l021_uart_write_emergency(&g_diag_uart, (const uint8_t *)data, len);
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
