#ifndef BSP_MCU_DEMO_AT32L021_PORT_H
#define BSP_MCU_DEMO_AT32L021_PORT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "at32l021.h"
#include "core/boot_handoff.h"
#include "core/err.h"
#include "core/types.h"

typedef struct
{
    usart_type *usart;
    crm_periph_clock_type usart_clk;
    gpio_type *tx_port;
    uint16_t tx_pin;
    gpio_pins_source_type tx_pin_source;
    gpio_mux_sel_type tx_mux;
    crm_periph_clock_type tx_gpio_clk;
    gpio_type *rx_port;
    uint16_t rx_pin;
    gpio_pins_source_type rx_pin_source;
    gpio_mux_sel_type rx_mux;
    crm_periph_clock_type rx_gpio_clk;
} at32l021_uart_cfg_t;

typedef enum
{
    AT32L021_CLK_SRC_HICK_8MHZ = 0,
    AT32L021_CLK_SRC_HEXT = 1,
    AT32L021_CLK_SRC_HICK_FALLBACK = 2,
} at32l021_clk_src_t;

/**
 * @brief Configure AT32L021 system clock to 80 MHz (HEXT 8 MHz -> PLL x10, HICK/2 -> PLL x20 fallback).
 * @param out_src Optional destination for the selected clock source.
 */
CORE_NODISCARD keel_err_t at32l021_port_clock_init_80mhz(at32l021_clk_src_t *out_src);

/**
 * @brief Safely return AT32L021 system clock to default 8 MHz HICK before Boot -> App jump.
 */
void at32l021_port_clock_deinit_hick(void);

/**
 * @brief Initialize an AT32L021 USART peripheral for polling diagnostic TX/RX.
 */
CORE_NODISCARD keel_err_t at32l021_uart_init(const at32l021_uart_cfg_t *cfg, uint32_t baudrate);

/**
 * @brief Flush pending TX bytes (bounded poll) and disable an AT32L021 USART before jump.
 */
void at32l021_uart_deinit(const at32l021_uart_cfg_t *cfg);

/**
 * @brief Synchronously transmit @p len bytes over an AT32L021 USART with timeout.
 */
CORE_NODISCARD keel_err_t at32l021_uart_write(const at32l021_uart_cfg_t *cfg, const uint8_t *data,
                                              size_t len, uint32_t timeout_ms);

/**
 * @brief Emergency SysTick-free USART write using bounded register polling.
 * @note  Safe when PRIMASK=1 (e.g., assert/panic paths).
 */
void at32l021_uart_write_emergency(const at32l021_uart_cfg_t *cfg, const uint8_t *data, size_t len);

/**
 * @brief Read and validate the Tier-1 backup token stored in ERTC->dt1..dt2 (survives Standby).
 */
bool at32l021_backup_token_read(boot_token_t *out_tok);

/**
 * @brief Write a Tier-1 backup token (raw + ~raw) to ERTC->dt1..dt2.
 */
void at32l021_backup_token_write(const boot_token_t *tok);

/**
 * @brief Clear the Tier-1 backup token in ERTC->dt1..dt2.
 */
void at32l021_backup_token_clear(void);

#endif /* BSP_MCU_DEMO_AT32L021_PORT_H */
