#include "middleware/foc_ctrl.h"
#include "middleware/foc_math.h"

#include <math.h>
#include <stddef.h>

/* Alignment state machine durations in 40 kHz ticks. */
#define FOC_ALIGN_HOLD1_TICKS 12000u /* 300 ms: lock rotor to theta_e = 0 */
#define FOC_ALIGN_SWEEP_TICKS 16000u /* 400 ms: sweep theta_e 0 -> +2*pi */
#define FOC_ALIGN_HOLDM_TICKS \
    8000u /* 200 ms: settle at +2*pi, measure p & dir */
#define FOC_ALIGN_RETURN_TICKS 16000u /* 400 ms: sweep back +2*pi -> 0 */
#define FOC_ALIGN_HOLD2_TICKS 12000u  /* 300 ms: settle at 0 and latch offset */

void foc_params_default_cba03(foc_params_t *params)
{
    if (params == NULL)
    {
        return;
    }

    params->pole_pairs = 14u;
    params->enc_dir = 1;
    params->zero_offset_rad = 0.0f;

    /* Conservative ~300 Hz current loop for Rs~0.414 ohm, L~45 uH. */
    params->kp_id = 0.10f;
    params->ki_id = 800.0f;
    params->kp_iq = 0.10f;
    params->ki_iq = 800.0f;

    /* Gentle cascaded outer loops (rotor frame, GR=9). */
    params->kp_vel = 0.04f;
    params->ki_vel = 0.40f;
    params->kp_pos = 8.0f;

    /* Safe limits (up to 4 A, ~220 RPM output / 2000 RPM rotor). */
    params->i_limit_a = 4.0f;
    params->i_fault_a = 15.0f;
    params->v_bus_min = 10.0f;
    params->v_bus_max = 60.0f;
    params->v_mod_ratio = 0.85f;
    params->min_duty = 0.05f;
    params->max_duty = 0.90f;
    params->max_sample_duty = 0.85f;
    params->vel_limit_rad_s = 210.0f;
    params->align_voltage_v = 1.0f;

    params->dt_fast_s = 1.0f / 40000.0f;
    params->outer_div = 10u; /* 4 kHz outer loop */
}

void foc_pi_init(foc_pi_t *pi, float kp, float ki, float out_min, float out_max)
{
    if (pi == NULL)
    {
        return;
    }

    pi->kp = kp;
    pi->ki = ki;
    pi->integral = 0.0f;
    pi->out_min = out_min;
    pi->out_max = out_max;
}

void foc_pi_reset(foc_pi_t *pi)
{
    if (pi != NULL)
    {
        pi->integral = 0.0f;
    }
}

float foc_pi_step(foc_pi_t *pi, float error, float dt_s)
{
    if (pi == NULL)
    {
        return 0.0f;
    }

    float p_term = pi->kp * error;
    float next_int = pi->integral + (pi->ki * error * dt_s);
    float raw_out = p_term + next_int;
    float clamped = foc_clampf(raw_out, pi->out_min, pi->out_max);

    /* Clamping anti-windup: only integrate when not pushing deeper into saturation. */
    bool sat_hi = (raw_out > pi->out_max) && (error > 0.0f);
    bool sat_lo = (raw_out < pi->out_min) && (error < 0.0f);
    if (!sat_hi && !sat_lo)
    {
        pi->integral = foc_clampf(next_int, pi->out_min, pi->out_max);
    }

    return clamped;
}

static void foc_reset_runtime(foc_ctrl_t *ctrl)
{
    foc_pi_reset(&ctrl->pi_id);
    foc_pi_reset(&ctrl->pi_iq);
    foc_pi_reset(&ctrl->pi_vel);
    ctrl->vd = 0.0f;
    ctrl->vq = 0.0f;
    ctrl->iq_ref = 0.0f;
    ctrl->vel_ref = 0.0f;
    ctrl->prev_da = 0.5f;
    ctrl->prev_db = 0.5f;
    ctrl->prev_dc = 0.5f;
    ctrl->outer_cnt = 0u;
    ctrl->align_ticks = 0u;
}

keel_err_t foc_ctrl_init(foc_ctrl_t *ctrl, const foc_params_t *params)
{
    if ((ctrl == NULL) || (params == NULL) || (params->pole_pairs == 0u) ||
        (params->dt_fast_s <= 0.0f) || (params->outer_div == 0u))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    ctrl->params = *params;
    ctrl->mode = FOC_MODE_IDLE;
    ctrl->fault_mask = FOC_FAULT_NONE;
    ctrl->calibrated = false;

    foc_pi_init(&ctrl->pi_id, params->kp_id, params->ki_id, -24.0f, 24.0f);
    foc_pi_init(&ctrl->pi_iq, params->kp_iq, params->ki_iq, -24.0f, 24.0f);
    foc_pi_init(&ctrl->pi_vel, params->kp_vel, params->ki_vel,
                -params->i_limit_a, params->i_limit_a);

    ctrl->target_iq = 0.0f;
    ctrl->target_vel = 0.0f;
    ctrl->target_pos = 0.0f;
    ctrl->openloop_vd = 0.0f;
    ctrl->openloop_vq = 0.0f;
    ctrl->openloop_omega_e = 0.0f;
    ctrl->openloop_theta_e = 0.0f;
    ctrl->ia = 0.0f;
    ctrl->ib = 0.0f;
    ctrl->ic = 0.0f;
    ctrl->id = 0.0f;
    ctrl->iq = 0.0f;
    ctrl->elec_angle_rad = 0.0f;
    ctrl->align_mech_start = 0.0f;

    foc_reset_runtime(ctrl);
    return KEEL_OK;
}

void foc_ctrl_clear_faults(foc_ctrl_t *ctrl)
{
    if (ctrl != NULL)
    {
        ctrl->fault_mask = FOC_FAULT_NONE;
        ctrl->mode = FOC_MODE_IDLE;
        foc_reset_runtime(ctrl);
    }
}

keel_err_t foc_ctrl_set_mode(foc_ctrl_t *ctrl, foc_mode_t mode, float param0,
                             float param1)
{
    if (ctrl == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (mode == FOC_MODE_IDLE)
    {
        ctrl->mode = FOC_MODE_IDLE;
        foc_reset_runtime(ctrl);
        return KEEL_OK;
    }

    if (ctrl->fault_mask != FOC_FAULT_NONE)
    {
        return KEEL_ERR_STATE;
    }

    if (((mode == FOC_MODE_CURRENT) || (mode == FOC_MODE_VELOCITY) ||
         (mode == FOC_MODE_POSITION)) &&
        !ctrl->calibrated)
    {
        ctrl->fault_mask |= FOC_FAULT_NOT_CALIBRATED;
        return KEEL_ERR_STATE;
    }

    if (mode != ctrl->mode)
    {
        foc_reset_runtime(ctrl);
        ctrl->mode = mode;
    }

    if (mode == FOC_MODE_ALIGN)
    {
        ctrl->align_ticks = 0u;
    }
    else if (mode == FOC_MODE_OPENLOOP)
    {
        ctrl->openloop_vd = foc_clampf(param1, -2.4f, 2.4f);
        ctrl->openloop_vq = foc_clampf(param0, -2.4f, 2.4f);
        ctrl->openloop_omega_e = 0.0f;
    }
    else if (mode == FOC_MODE_CURRENT)
    {
        ctrl->target_iq =
            foc_clampf(param0, -ctrl->params.i_limit_a, ctrl->params.i_limit_a);
    }
    else if (mode == FOC_MODE_VELOCITY)
    {
        ctrl->target_vel = foc_clampf(param0, -ctrl->params.vel_limit_rad_s,
                                      ctrl->params.vel_limit_rad_s);
    }
    else if (mode == FOC_MODE_POSITION)
    {
        ctrl->target_pos = param0;
    }
    else
    {
        return KEEL_ERR_INVALID_ARG;
    }

    return KEEL_OK;
}

static bool foc_check_faults(foc_ctrl_t *ctrl, const foc_meas_t *meas)
{
    if (meas->v_bus > ctrl->params.v_bus_max)
    {
        ctrl->fault_mask |= FOC_FAULT_OVERVOLTAGE;
    }
    if (meas->v_bus < ctrl->params.v_bus_min)
    {
        ctrl->fault_mask |= FOC_FAULT_UNDERVOLTAGE;
    }
    if ((fabsf(ctrl->ia) > ctrl->params.i_fault_a) ||
        (fabsf(ctrl->ib) > ctrl->params.i_fault_a) ||
        (fabsf(ctrl->ic) > ctrl->params.i_fault_a))
    {
        ctrl->fault_mask |= FOC_FAULT_OVERCURRENT;
    }

    return (ctrl->fault_mask != FOC_FAULT_NONE);
}

static void foc_limit_voltage_circle(float v_max, float *vd, float *vq)
{
    float v_sq = ((*vd) * (*vd)) + ((*vq) * (*vq));
    float max_sq = v_max * v_max;

    if ((v_sq > max_sq) && (v_sq > 1e-12f))
    {
        float scale = v_max / sqrtf(v_sq);
        *vd *= scale;
        *vq *= scale;
    }
}

static void foc_step_align(foc_ctrl_t *ctrl, const foc_meas_t *meas,
                           float *out_theta, float *out_vd, float *out_vq)
{
    const uint32_t t1 = FOC_ALIGN_HOLD1_TICKS;
    const uint32_t t2 = t1 + FOC_ALIGN_SWEEP_TICKS;
    const uint32_t t3 = t2 + FOC_ALIGN_HOLDM_TICKS;
    const uint32_t t4 = t3 + FOC_ALIGN_RETURN_TICKS;
    const uint32_t t5 = t4 + FOC_ALIGN_HOLD2_TICKS;

    *out_vd = ctrl->params.align_voltage_v;
    *out_vq = 0.0f;

    if (ctrl->align_ticks < t1)
    {
        *out_theta = 0.0f;
        if (ctrl->align_ticks == (t1 - 1u))
        {
            ctrl->align_mech_start = meas->mech_pos_rad;
        }
    }
    else if (ctrl->align_ticks < t2)
    {
        float frac =
            (float)(ctrl->align_ticks - t1) / (float)FOC_ALIGN_SWEEP_TICKS;
        *out_theta = frac * FOC_TWO_PI;
    }
    else if (ctrl->align_ticks < t3)
    {
        *out_theta = FOC_TWO_PI;
        if (ctrl->align_ticks == (t3 - 1u))
        {
            float delta = meas->mech_pos_rad - ctrl->align_mech_start;
            ctrl->params.enc_dir = (delta >= 0.0f) ? 1 : -1;
            float abs_delta = fabsf(delta);
            if (abs_delta > 0.10f)
            {
                float p_est = (FOC_TWO_PI / abs_delta) + 0.5f;
                if ((p_est >= 4.0f) && (p_est <= 32.0f))
                {
                    ctrl->params.pole_pairs = (uint8_t)p_est;
                }
            }
        }
    }
    else if (ctrl->align_ticks < t4)
    {
        float frac =
            (float)(ctrl->align_ticks - t3) / (float)FOC_ALIGN_RETURN_TICKS;
        *out_theta = (1.0f - frac) * FOC_TWO_PI;
    }
    else if (ctrl->align_ticks < t5)
    {
        *out_theta = 0.0f;
    }
    else
    {
        *out_theta = 0.0f;
        ctrl->params.zero_offset_rad = meas->single_turn_rad;
        ctrl->calibrated = true;
        ctrl->mode = FOC_MODE_IDLE;
        *out_vd = 0.0f;
        return;
    }

    ctrl->align_ticks++;
}

void foc_ctrl_step(foc_ctrl_t *ctrl, const foc_meas_t *meas, foc_out_t *out)
{
    if ((ctrl == NULL) || (meas == NULL) || (out == NULL))
    {
        return;
    }

    foc_reconstruct_currents(meas->ia_raw, meas->ib_raw, meas->ic_raw,
                             ctrl->prev_da, ctrl->prev_db, ctrl->prev_dc,
                             ctrl->params.max_sample_duty, &ctrl->ia, &ctrl->ib,
                             &ctrl->ic);

    float sign = (ctrl->params.enc_dir < 0) ? -1.0f : 1.0f;
    ctrl->elec_angle_rad =
        foc_wrap_2pi(sign * (float)ctrl->params.pole_pairs *
                     (meas->single_turn_rad - ctrl->params.zero_offset_rad));

    float sin_t = 0.0f;
    float cos_t = 1.0f;
    foc_sincos(ctrl->elec_angle_rad, &sin_t, &cos_t);

    float i_alpha = 0.0f;
    float i_beta = 0.0f;
    foc_clarke(ctrl->ia, ctrl->ib, ctrl->ic, &i_alpha, &i_beta);
    foc_park(i_alpha, i_beta, sin_t, cos_t, &ctrl->id, &ctrl->iq);

    if (foc_check_faults(ctrl, meas) || (ctrl->mode == FOC_MODE_IDLE))
    {
        if (ctrl->fault_mask != FOC_FAULT_NONE)
        {
            ctrl->mode = FOC_MODE_IDLE;
        }
        foc_reset_runtime(ctrl);
        out->pwm_enable = false;
        out->da = 0.5f;
        out->db = 0.5f;
        out->dc = 0.5f;
        return;
    }

    float v_max = meas->v_bus * FOC_INV_SQRT3 * ctrl->params.v_mod_ratio;
    float theta_cmd = ctrl->elec_angle_rad;
    float vd = 0.0f;
    float vq = 0.0f;

    if (ctrl->mode == FOC_MODE_ALIGN)
    {
        foc_step_align(ctrl, meas, &theta_cmd, &vd, &vq);
        if (ctrl->mode == FOC_MODE_IDLE)
        {
            out->pwm_enable = false;
            out->da = 0.5f;
            out->db = 0.5f;
            out->dc = 0.5f;
            return;
        }
    }
    else if (ctrl->mode == FOC_MODE_OPENLOOP)
    {
        ctrl->openloop_theta_e =
            foc_wrap_2pi(ctrl->openloop_theta_e +
                         (ctrl->openloop_omega_e * ctrl->params.dt_fast_s));
        theta_cmd = ctrl->openloop_theta_e;
        vd = ctrl->openloop_vd;
        vq = ctrl->openloop_vq;
    }
    else
    {
        /* Closed-loop outer decimation (position / velocity). */
        ctrl->outer_cnt++;
        if (ctrl->outer_cnt >= ctrl->params.outer_div)
        {
            float dt_outer =
                ctrl->params.dt_fast_s * (float)ctrl->params.outer_div;
            ctrl->outer_cnt = 0u;

            if (ctrl->mode == FOC_MODE_POSITION)
            {
                float pos_err = ctrl->target_pos - meas->mech_pos_rad;
                ctrl->vel_ref = foc_clampf(ctrl->params.kp_pos * pos_err,
                                           -ctrl->params.vel_limit_rad_s,
                                           ctrl->params.vel_limit_rad_s);
                ctrl->iq_ref =
                    sign * foc_pi_step(&ctrl->pi_vel,
                                       ctrl->vel_ref - meas->mech_vel_rad_s,
                                       dt_outer);
            }
            else if (ctrl->mode == FOC_MODE_VELOCITY)
            {
                ctrl->vel_ref = ctrl->target_vel;
                ctrl->iq_ref =
                    sign * foc_pi_step(&ctrl->pi_vel,
                                       ctrl->vel_ref - meas->mech_vel_rad_s,
                                       dt_outer);
            }
            else
            {
                ctrl->iq_ref = ctrl->target_iq;
            }
        }
        else if (ctrl->mode == FOC_MODE_CURRENT)
        {
            ctrl->iq_ref = ctrl->target_iq;
        }
        else
        {
            /* Hold last outer-loop iq_ref between decimated ticks. */
        }

        ctrl->pi_id.out_min = -v_max;
        ctrl->pi_id.out_max = v_max;
        ctrl->pi_iq.out_min = -v_max;
        ctrl->pi_iq.out_max = v_max;

        vd = foc_pi_step(&ctrl->pi_id, 0.0f - ctrl->id, ctrl->params.dt_fast_s);
        vq = foc_pi_step(&ctrl->pi_iq, ctrl->iq_ref - ctrl->iq,
                         ctrl->params.dt_fast_s);
    }

    foc_limit_voltage_circle(v_max, &vd, &vq);
    ctrl->vd = vd;
    ctrl->vq = vq;

    float sin_cmd = sin_t;
    float cos_cmd = cos_t;
    if ((ctrl->mode == FOC_MODE_ALIGN) || (ctrl->mode == FOC_MODE_OPENLOOP))
    {
        foc_sincos(theta_cmd, &sin_cmd, &cos_cmd);
    }

    float v_alpha = 0.0f;
    float v_beta = 0.0f;
    foc_inv_park(vd, vq, sin_cmd, cos_cmd, &v_alpha, &v_beta);
    foc_svpwm(v_alpha, v_beta, meas->v_bus, ctrl->params.min_duty,
              ctrl->params.max_duty, &out->da, &out->db, &out->dc);

    ctrl->prev_da = out->da;
    ctrl->prev_db = out->db;
    ctrl->prev_dc = out->dc;
    out->pwm_enable = true;
}
