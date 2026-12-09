#include "bsp/bsp.h"
#include "board_internal.h"
#include "host_port.h"

keel_err_t bsp_stage1_early_init(void)
{
    return host_time_init();
}

keel_err_t bsp_stage3_device_init(void)
{
    return board_led_init_all();
}
