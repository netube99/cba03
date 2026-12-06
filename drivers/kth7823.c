#include "drivers/kth7823.h"

#include <stddef.h>

#define KTH7823_TWO_PI 6.28318530717958647692f
#define KTH7823_RAD_PER_COUNT (KTH7823_TWO_PI / DRV_KTH7823_CPR)

keel_err_t drv_kth7823_init(drv_kth7823_t *enc, float vel_lpf_alpha)
{
    keel_err_t err = KEEL_OK;

    if ((enc == NULL) || (vel_lpf_alpha <= 0.0f) || (vel_lpf_alpha > 1.0f))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    enc->raw = 0u;
    enc->prev_raw = 0u;
    enc->turns = 0;
    enc->initialized = false;
    enc->single_turn_rad = 0.0f;
    enc->mech_angle_rad = 0.0f;
    enc->velocity_rad_s = 0.0f;
    enc->vel_lpf_alpha = vel_lpf_alpha;

    if ((enc->ops != NULL) && (enc->ops->init != NULL))
    {
        err = enc->ops->init(enc->ctx);
    }

    return err;
}

void drv_kth7823_update_raw(drv_kth7823_t *enc, uint16_t raw, float dt_s)
{
    if (enc == NULL)
    {
        return;
    }

    if (!enc->initialized)
    {
        enc->raw = raw;
        enc->prev_raw = raw;
        enc->turns = 0;
        enc->single_turn_rad = (float)raw * KTH7823_RAD_PER_COUNT;
        enc->mech_angle_rad = enc->single_turn_rad;
        enc->velocity_rad_s = 0.0f;
        enc->initialized = true;
        return;
    }

    int32_t diff = (int32_t)raw - (int32_t)enc->prev_raw;
    if (diff > DRV_KTH7823_HALF_CPR)
    {
        diff -= (int32_t)DRV_KTH7823_CPR;
        enc->turns--;
    }
    else if (diff < -DRV_KTH7823_HALF_CPR)
    {
        diff += (int32_t)DRV_KTH7823_CPR;
        enc->turns++;
    }
    else
    {
        /* No wrap-around across 0/65535 boundary. */
    }

    enc->prev_raw = raw;
    enc->raw = raw;
    enc->single_turn_rad = (float)raw * KTH7823_RAD_PER_COUNT;
    enc->mech_angle_rad =
        ((float)enc->turns * KTH7823_TWO_PI) + enc->single_turn_rad;

    if (dt_s > 0.0f)
    {
        float inst_vel = ((float)diff * KTH7823_RAD_PER_COUNT) / dt_s;
        enc->velocity_rad_s +=
            enc->vel_lpf_alpha * (inst_vel - enc->velocity_rad_s);
    }
}

keel_err_t drv_kth7823_poll(drv_kth7823_t *enc, float dt_s)
{
    uint16_t raw = 0u;
    keel_err_t err = KEEL_OK;

    if ((enc == NULL) || (enc->ops == NULL) || (enc->ops->read_raw == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    err = enc->ops->read_raw(enc->ctx, &raw);
    if (err != KEEL_OK)
    {
        return err;
    }

    drv_kth7823_update_raw(enc, raw, dt_s);
    return KEEL_OK;
}

float drv_kth7823_elec_angle(const drv_kth7823_t *enc, uint8_t pole_pairs,
                             int8_t dir, float zero_offset_rad)
{
    if (enc == NULL)
    {
        return 0.0f;
    }

    float sign = (dir < 0) ? -1.0f : 1.0f;
    float angle =
        sign * (float)pole_pairs * (enc->single_turn_rad - zero_offset_rad);
    float turns = angle * (1.0f / KTH7823_TWO_PI);
    int32_t whole = (int32_t)turns;
    float wrapped = angle - ((float)whole * KTH7823_TWO_PI);

    if (wrapped < 0.0f)
    {
        wrapped += KTH7823_TWO_PI;
    }
    if (wrapped >= KTH7823_TWO_PI)
    {
        wrapped -= KTH7823_TWO_PI;
    }

    return wrapped;
}

static float wrap_unit(float x)
{
    int32_t whole = (int32_t)x;
    float frac = x - (float)whole;
    if (frac < 0.0f)
    {
        frac += 1.0f;
    }
    if (frac >= 1.0f)
    {
        frac -= 1.0f;
    }
    return frac;
}

float drv_kth7823_vernier_delta(uint16_t raw_pri, uint16_t raw_sec,
                                bool sec_reversed)
{
    float f = (float)raw_pri / DRV_KTH7823_CPR;
    float s_cnt =
        sec_reversed ? (DRV_KTH7823_CPR - (float)raw_sec) : (float)raw_sec;
    float s = wrap_unit(s_cnt / DRV_KTH7823_CPR);
    return wrap_unit(s - f);
}

keel_err_t drv_kth7823_vernier_turns(uint16_t raw_pri, uint16_t raw_sec,
                                     bool sec_reversed, float zero_delta,
                                     int32_t *out_turns)
{
    if (out_turns == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if ((raw_sec == 0x0000u) || (raw_sec == 0xFFFFu))
    {
        return KEEL_ERR_IO;
    }

    /* 30:27 gear ratio: Vernier phase delta advances by 3/27 = 1/9 per rotor turn. */
    float delta = drv_kth7823_vernier_delta(raw_pri, raw_sec, sec_reversed);
    float rel = wrap_unit(delta - zero_delta);
    if (rel >= 0.5f)
    {
        rel -= 1.0f;
    }

    /* Nearest integer turn in [-4, +4]. */
    float turns_f = rel * 9.0f;
    int32_t turns = (turns_f >= 0.0f) ? (int32_t)(turns_f + 0.5f)
                                      : (int32_t)(turns_f - 0.5f);
    *out_turns = turns;
    return KEEL_OK;
}
