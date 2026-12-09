#include "bsp/bsp.h"
#include "board_internal.h"
#include "board_rev_cfg.h"
#include "mcu_port.h"

typedef struct
{
    gpio_type *port;
    uint16_t pin;
    crm_periph_clock_type clk;
    bool initial_high;
} board_led_pin_t;

static board_led_pin_t g_hb_led_pin = {
    .port = BOARD_HB_LED_PORT,
    .pin = BOARD_HB_LED_PIN,
    .clk = BOARD_HB_LED_CLK,
    .initial_high = BOARD_HB_LED_ACTIVE_LOW,
};

static board_led_pin_t g_st_led_pin = {
    .port = BOARD_ST_LED_PORT,
    .pin = BOARD_ST_LED_PIN,
    .clk = BOARD_ST_LED_CLK,
    .initial_high = BOARD_ST_LED_ACTIVE_LOW,
};

static keel_err_t board_led_pin_init(void *ctx)
{
    const board_led_pin_t *pin = (const board_led_pin_t *)ctx;
    gpio_init_type init_cfg;

    if ((pin == NULL) || (pin->port == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    crm_periph_clock_enable(pin->clk, TRUE);
    if (pin->initial_high)
    {
        pin->port->scr = pin->pin;
    }
    else
    {
        pin->port->clr = pin->pin;
    }

    gpio_default_para_init(&init_cfg);
    init_cfg.gpio_drive_strength = GPIO_DRIVE_STRENGTH_STRONGER;
    init_cfg.gpio_out_type = GPIO_OUTPUT_PUSH_PULL;
    init_cfg.gpio_mode = GPIO_MODE_OUTPUT;
    init_cfg.gpio_pins = pin->pin;
    init_cfg.gpio_pull = GPIO_PULL_NONE;
    gpio_init(pin->port, &init_cfg);
    return KEEL_OK;
}

static keel_err_t board_led_pin_write(void *ctx, bool level_high)
{
    const board_led_pin_t *pin = (const board_led_pin_t *)ctx;

    if ((pin == NULL) || (pin->port == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (level_high)
    {
        pin->port->scr = pin->pin;
    }
    else
    {
        pin->port->clr = pin->pin;
    }
    return KEEL_OK;
}

static keel_err_t board_led_pin_toggle(void *ctx)
{
    const board_led_pin_t *pin = (const board_led_pin_t *)ctx;

    if ((pin == NULL) || (pin->port == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pin->port->togr = pin->pin;
    return KEEL_OK;
}

static const drv_led_ops_t g_board_led_ops = {
    .init = board_led_pin_init,
    .write = board_led_pin_write,
    .toggle = board_led_pin_toggle,
};

static drv_led_t g_hb_led = {
    .ops = &g_board_led_ops,
    .ctx = &g_hb_led_pin,
    .active_low = BOARD_HB_LED_ACTIVE_LOW,
    .is_on = false,
};

static drv_led_t g_st_led = {
    .ops = &g_board_led_ops,
    .ctx = &g_st_led_pin,
    .active_low = BOARD_ST_LED_ACTIVE_LOW,
    .is_on = false,
};

keel_err_t board_led_init_all(void)
{
    keel_err_t err = drv_led_init(&g_hb_led);
    if (err != KEEL_OK)
    {
        return err;
    }

    err = drv_led_init(&g_st_led);
    if (err != KEEL_OK)
    {
        return err;
    }

    return drv_led_set(&g_st_led, true);
}

drv_led_t *bsp_heartbeat_led(void)
{
    return &g_hb_led;
}
