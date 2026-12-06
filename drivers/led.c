#include "drivers/led.h"
#include <stddef.h>

static bool drv_led_is_valid(const drv_led_t *led)
{
    return (led != NULL) && (led->ops != NULL) && (led->ops->write != NULL);
}

keel_err_t drv_led_init(drv_led_t *led)
{
    keel_err_t err = KEEL_OK;

    if (!drv_led_is_valid(led))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (led->ops->init != NULL)
    {
        err = led->ops->init(led->ctx);
        if (err != KEEL_OK)
        {
            return err;
        }
    }

    return drv_led_set(led, false);
}

keel_err_t drv_led_set(drv_led_t *led, bool on)
{
    bool level_high = false;
    keel_err_t err = KEEL_OK;

    if (!drv_led_is_valid(led))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    level_high = led->active_low ? (!on) : on;
    err = led->ops->write(led->ctx, level_high);
    if (err == KEEL_OK)
    {
        led->is_on = on;
    }

    return err;
}

keel_err_t drv_led_toggle(drv_led_t *led)
{
    keel_err_t err = KEEL_OK;

    if (!drv_led_is_valid(led))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (led->ops->toggle != NULL)
    {
        err = led->ops->toggle(led->ctx);
        if (err == KEEL_OK)
        {
            led->is_on = !led->is_on;
        }
        return err;
    }

    return drv_led_set(led, !led->is_on);
}
