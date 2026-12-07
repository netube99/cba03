#include "bsp/bsp_motor.h"

static uint32_t g_isr_cnt = 0u;

keel_err_t bsp_can_send(const bsp_can_frame_t *frame)
{
    if (frame == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    return KEEL_OK;
}

bool bsp_can_recv(bsp_can_frame_t *out_frame)
{
    UNUSED(out_frame);
    return false;
}

void bsp_can_poll_recovery(void)
{
}

keel_err_t bsp_motor_start(bsp_foc_isr_cb_t cb)
{
    UNUSED(cb);
    return KEEL_OK;
}

void bsp_motor_stop(void)
{
}

uint32_t bsp_motor_isr_count(void)
{
    return g_isr_cnt;
}

keel_err_t bsp_motor_read_sec_encoder(uint16_t *out_raw)
{
    if (out_raw == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    *out_raw = 12345u;
    return KEEL_OK;
}
