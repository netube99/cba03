#include "mcu_port.h"
#include "core/osal_port.h"

#define UART_EMERGENCY_POLL_LIMIT 50000u

static void config_uart_pin(gpio_type *port, uint16_t pin, gpio_pins_source_type pin_source,
                            gpio_mux_sel_type mux, crm_periph_clock_type gpio_clk,
                            gpio_pull_type pull)
{
    gpio_init_type gpio_init_struct;

    crm_periph_clock_enable(gpio_clk, TRUE);
    gpio_default_para_init(&gpio_init_struct);
    gpio_init_struct.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    gpio_init_struct.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    gpio_init_struct.gpio_mode = GPIO_MODE_MUX;
    gpio_init_struct.gpio_pins = pin;
    gpio_init_struct.gpio_pull = pull;
    gpio_init(port, &gpio_init_struct);

    gpio_pin_mux_config(port, pin_source, mux);
}

keel_err_t at32l021_uart_init(const at32l021_uart_cfg_t *cfg, uint32_t baudrate)
{
    if ((cfg == NULL) || (cfg->usart == NULL) || (cfg->tx_port == NULL) || (baudrate == 0u))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    crm_periph_clock_enable(cfg->usart_clk, TRUE);
    config_uart_pin(cfg->tx_port, cfg->tx_pin, cfg->tx_pin_source, cfg->tx_mux, cfg->tx_gpio_clk,
                    GPIO_PULL_NONE);

    if (cfg->rx_port != NULL)
    {
        config_uart_pin(cfg->rx_port, cfg->rx_pin, cfg->rx_pin_source, cfg->rx_mux,
                        cfg->rx_gpio_clk, GPIO_PULL_UP);
    }

    usart_enable(cfg->usart, FALSE);
    usart_init(cfg->usart, baudrate, USART_DATA_8BITS, USART_STOP_1_BIT);
    usart_transmitter_enable(cfg->usart, TRUE);
    if (cfg->rx_port != NULL)
    {
        usart_receiver_enable(cfg->usart, TRUE);
    }
    usart_enable(cfg->usart, TRUE);

    return KEEL_OK;
}

void at32l021_uart_deinit(const at32l021_uart_cfg_t *cfg)
{
    uint32_t polls = UART_EMERGENCY_POLL_LIMIT;

    if ((cfg == NULL) || (cfg->usart == NULL))
    {
        return;
    }

    while ((usart_flag_get(cfg->usart, USART_TDC_FLAG) == RESET) && (polls > 0u))
    {
        polls--;
    }

    usart_enable(cfg->usart, FALSE);
    usart_transmitter_enable(cfg->usart, FALSE);
    usart_receiver_enable(cfg->usart, FALSE);
    crm_periph_clock_enable(cfg->usart_clk, FALSE);
}

static keel_err_t wait_usart_flag(usart_type *usart, uint32_t flag, uint32_t start,
                                  uint32_t timeout_ms)
{
    while (usart_flag_get(usart, flag) == RESET)
    {
        if ((timeout_ms == 0u) || ((uint32_t)(osal_port_tick_ms() - start) >= timeout_ms))
        {
            return KEEL_ERR_TIMEOUT;
        }
    }
    return KEEL_OK;
}

keel_err_t at32l021_uart_write(const at32l021_uart_cfg_t *cfg, const uint8_t *data, size_t len,
                               uint32_t timeout_ms)
{
    uint32_t start = osal_port_tick_ms();
    keel_err_t err = KEEL_OK;

    if ((cfg == NULL) || (cfg->usart == NULL) || (data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }
    if (len == 0u)
    {
        return KEEL_OK;
    }

    for (size_t i = 0u; i < len; i++)
    {
        err = wait_usart_flag(cfg->usart, USART_TDBE_FLAG, start, timeout_ms);
        if (err != KEEL_OK)
        {
            return err;
        }
        usart_data_transmit(cfg->usart, (uint16_t)data[i]);
    }

    if (timeout_ms == 0u)
    {
        return KEEL_OK;
    }

    return wait_usart_flag(cfg->usart, USART_TDC_FLAG, start, timeout_ms);
}

void at32l021_uart_write_emergency(const at32l021_uart_cfg_t *cfg, const uint8_t *data, size_t len)
{
    if ((cfg == NULL) || (cfg->usart == NULL) || (data == NULL) || (len == 0u))
    {
        return;
    }

    for (size_t i = 0u; i < len; i++)
    {
        uint32_t polls = UART_EMERGENCY_POLL_LIMIT;
        while ((usart_flag_get(cfg->usart, USART_TDBE_FLAG) == RESET) && (polls > 0u))
        {
            polls--;
        }
        if (polls == 0u)
        {
            return;
        }
        usart_data_transmit(cfg->usart, (uint16_t)data[i]);
    }

    {
        uint32_t polls = UART_EMERGENCY_POLL_LIMIT;
        while ((usart_flag_get(cfg->usart, USART_TDC_FLAG) == RESET) && (polls > 0u))
        {
            polls--;
        }
    }
}
