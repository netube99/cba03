#ifndef DRIVERS_LED_H
#define DRIVERS_LED_H

#include <stdbool.h>
#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Self-contained hardware operations injected by BSP for a status LED.
 */
typedef struct
{
    /** Optional hardware initialization callback (may be NULL). */
    keel_err_t (*init)(void *ctx);
    /** Required callback to drive physical output high (true) or low (false). */
    keel_err_t (*write)(void *ctx, bool level_high);
    /** Optional fast hardware toggle callback (may be NULL; falls back to write). */
    keel_err_t (*toggle)(void *ctx);
} drv_led_ops_t;

/**
 * @brief Polarity-aware status LED instance (statically allocated, no heap).
 */
typedef struct
{
    const drv_led_ops_t *ops;
    void *ctx;
    bool active_low;
    bool is_on;
} drv_led_t;

CORE_NODISCARD keel_err_t drv_led_init(drv_led_t *led);
CORE_NODISCARD keel_err_t drv_led_set(drv_led_t *led, bool on);
CORE_NODISCARD keel_err_t drv_led_toggle(drv_led_t *led);

#ifdef __cplusplus
}
#endif

#endif /* DRIVERS_LED_H */
