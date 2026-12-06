#include "bsp/mcu/n32h473/mcu_port.h"

#include "n32h47x_48x.h"
#include "n32h47x_48x_gpio.h"
#include "n32h47x_48x_rcc.h"
#include "n32h47x_48x_usart.h"

#define UART_POLL_LIMIT 200000u

static bool g_uart3_ready = false;

keel_err_t n32h473_uart3_init(uint32_t baudrate)
{
    if (baudrate == 0u)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    RCC_EnableAHB1PeriphClk(RCC_AHB_PERIPHEN_GPIOB, ENABLE);
    RCC_EnableAPB1PeriphClk(RCC_APB1_PERIPH_USART3, ENABLE);

    GPIO_InitType gpio = {0};
    GPIO_InitStruct(&gpio);
    gpio.Pin = GPIO_PIN_10;
    gpio.GPIO_Mode = GPIO_MODE_AF_PP;
    gpio.GPIO_Slew_Rate = GPIO_SLEW_RATE_FAST;
    gpio.GPIO_Current = GPIO_DS_12mA;
    gpio.GPIO_Alternate = GPIO_AF17;
    GPIO_InitPeripheral(GPIOB, &gpio);

    gpio.Pin = GPIO_PIN_11;
    gpio.GPIO_Mode = GPIO_MODE_INPUT;
    gpio.GPIO_Pull = GPIO_PULL_UP;
    gpio.GPIO_Alternate = GPIO_AF18;
    GPIO_InitPeripheral(GPIOB, &gpio);

    USART_InitType usart = {0};
    USART_StructInit(&usart);
    usart.BaudRate = baudrate;
    usart.WordLength = USART_WL_8B;
    usart.StopBits = USART_STPB_1;
    usart.Parity = USART_PE_NO;
    usart.HardwareFlowControl = USART_HFCTRL_NONE;
    usart.Mode = USART_MODE_TX | USART_MODE_RX;
    USART_Init(USART3, &usart);
    USART_Enable(USART3, ENABLE);

    g_uart3_ready = true;
    return KEEL_OK;
}

static void uart3_tx_bounded(const char *data, size_t len)
{
    if ((!g_uart3_ready) || (data == NULL))
    {
        return;
    }

    for (size_t i = 0u; i < len; i++)
    {
        uint32_t guard = 0u;
        while ((USART_GetFlagStatus(USART3, USART_FLAG_TXDE) == RESET) &&
               (guard < UART_POLL_LIMIT))
        {
            guard++;
        }
        if (guard >= UART_POLL_LIMIT)
        {
            break;
        }
        USART_SendData(USART3, (uint8_t)data[i]);
    }
}

void n32h473_uart3_write(const char *data, size_t len)
{
    uart3_tx_bounded(data, len);
}

void n32h473_uart3_emergency_write(const char *data, size_t len)
{
    uart3_tx_bounded(data, len);
}
