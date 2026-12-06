#include "core/err.h"
#include "core/types.h"
#include "drivers/kth7823.h"
#include "middleware/can_proto.h"
#include "middleware/foc_ctrl.h"
#include "middleware/foc_math.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define TEST_ASSERT(cond)                                                    \
    do                                                                       \
    {                                                                        \
        if (!(cond))                                                         \
        {                                                                    \
            (void)fprintf(stderr, "TEST_ASSERT failed: %s (%s:%d)\n", #cond, \
                          __FILE__, __LINE__);                               \
            abort();                                                         \
        }                                                                    \
    } while (0)

#define TEST_NEAR(a, b, tol) TEST_ASSERT(fabsf((a) - (b)) <= (tol))

typedef struct
{
    uint16_t raw_value;
    keel_err_t next_err;
} mock_enc_ctx_t;

static keel_err_t mock_enc_read(void *ctx, uint16_t *out_raw)
{
    mock_enc_ctx_t *m = (mock_enc_ctx_t *)ctx;
    if (m->next_err != KEEL_OK)
    {
        return m->next_err;
    }
    *out_raw = m->raw_value;
    return KEEL_OK;
}

static void test_foc_math_trig_and_wrap(void)
{
    TEST_NEAR(foc_wrap_2pi(0.0f), 0.0f, 1e-6f);
    TEST_NEAR(foc_wrap_2pi(-0.5f), FOC_TWO_PI - 0.5f, 1e-5f);
    TEST_NEAR(foc_wrap_2pi((3.0f * FOC_TWO_PI) + 1.23f), 1.23f, 1e-4f);
    TEST_NEAR(foc_wrap_pi(FOC_PI + 0.5f), -FOC_PI + 0.5f, 1e-5f);
    TEST_NEAR(foc_wrap_pi(-FOC_PI - 0.5f), FOC_PI - 0.5f, 1e-5f);

    for (int32_t deg = -720; deg <= 720; deg += 3)
    {
        float rad = (float)deg * (FOC_PI / 180.0f);
        float s = 0.0f;
        float c = 0.0f;
        foc_sincos(rad, &s, &c);
        TEST_NEAR(s, sinf(rad), 2e-4f);
        TEST_NEAR(c, cosf(rad), 2e-4f);
    }
}

static void test_foc_math_transforms_and_svpwm(void)
{
    /* Balanced 3-phase currents: ia = I*cos(t), ib = I*cos(t-2pi/3), ic = I*cos(t+2pi/3). */
    float theta = 0.7f;
    float amp = 5.0f;
    float ia = amp * cosf(theta);
    float ib = amp * cosf(theta - (FOC_TWO_PI / 3.0f));
    float ic = amp * cosf(theta + (FOC_TWO_PI / 3.0f));

    float alpha = 0.0f;
    float beta = 0.0f;
    foc_clarke(ia, ib, ic, &alpha, &beta);
    TEST_NEAR(alpha, amp * cosf(theta), 1e-4f);
    TEST_NEAR(beta, amp * sinf(theta), 1e-4f);

    float s = 0.0f;
    float c = 0.0f;
    foc_sincos(theta, &s, &c);

    float d = 0.0f;
    float q = 0.0f;
    foc_park(alpha, beta, s, c, &d, &q);
    TEST_NEAR(d, amp, 2e-3f);
    TEST_NEAR(q, 0.0f, 2e-3f);

    float alpha2 = 0.0f;
    float beta2 = 0.0f;
    foc_inv_park(d, q, s, c, &alpha2, &beta2);
    TEST_NEAR(alpha2, alpha, 2e-3f);
    TEST_NEAR(beta2, beta, 2e-3f);

    /* SVPWM neutral point and line-to-line voltage fidelity. */
    float da = 0.0f;
    float db = 0.0f;
    float dc = 0.0f;
    foc_svpwm(0.0f, 0.0f, 24.0f, 0.05f, 0.90f, &da, &db, &dc);
    TEST_NEAR(da, 0.5f, 1e-6f);
    TEST_NEAR(db, 0.5f, 1e-6f);
    TEST_NEAR(dc, 0.5f, 1e-6f);

    /* Low Vbus guard. */
    foc_svpwm(5.0f, 5.0f, 0.5f, 0.05f, 0.90f, &da, &db, &dc);
    TEST_NEAR(da, 0.5f, 1e-6f);

    /* Linear modulation line-to-line check: (da - db)*Vbus == va - vb. */
    float v_alpha = 6.0f;
    float v_beta = -4.0f;
    float v_bus = 24.0f;
    foc_svpwm(v_alpha, v_beta, v_bus, 0.05f, 0.95f, &da, &db, &dc);
    float va_exp = v_alpha;
    float vb_exp = (-0.5f * v_alpha) + (FOC_SQRT3_OVER_2 * v_beta);
    float vc_exp = (-0.5f * v_alpha) - (FOC_SQRT3_OVER_2 * v_beta);
    TEST_NEAR((da - db) * v_bus, va_exp - vb_exp, 1e-4f);
    TEST_NEAR((db - dc) * v_bus, vb_exp - vc_exp, 1e-4f);
}

static void test_foc_math_kcl_reconstruct(void)
{
    float ia = 0.0f;
    float ib = 0.0f;
    float ic = 0.0f;

    /* All below threshold -> pass-through. */
    foc_reconstruct_currents(1.0f, -0.4f, -0.6f, 0.5f, 0.6f, 0.4f, 0.85f, &ia,
                             &ib, &ic);
    TEST_NEAR(ia, 1.0f, 1e-6f);
    TEST_NEAR(ib, -0.4f, 1e-6f);
    TEST_NEAR(ic, -0.6f, 1e-6f);

    /* Phase A duty > 0.85 -> reconstruct ia = -ib - ic. */
    foc_reconstruct_currents(99.0f, -0.4f, -0.6f, 0.90f, 0.4f, 0.3f, 0.85f, &ia,
                             &ib, &ic);
    TEST_NEAR(ia, 1.0f, 1e-6f);

    /* Phase B duty > 0.85 -> reconstruct ib = -ia - ic. */
    foc_reconstruct_currents(1.2f, 99.0f, -0.5f, 0.3f, 0.91f, 0.4f, 0.85f, &ia,
                             &ib, &ic);
    TEST_NEAR(ib, -0.7f, 1e-6f);

    /* Phase C duty > 0.85 -> reconstruct ic = -ia - ib. */
    foc_reconstruct_currents(1.2f, -0.5f, 99.0f, 0.3f, 0.4f, 0.92f, 0.85f, &ia,
                             &ib, &ic);
    TEST_NEAR(ic, -0.7f, 1e-6f);
}

static void test_kth7823_driver(void)
{
    static const drv_kth7823_ops_t ops = {
        .init = NULL,
        .read_raw = mock_enc_read,
    };
    mock_enc_ctx_t ctx = {
        .raw_value = 65000u,
        .next_err = KEEL_OK,
    };
    drv_kth7823_t enc = {
        .ops = &ops,
        .ctx = &ctx,
    };

    TEST_ASSERT(drv_kth7823_init(&enc, 0.0f) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(drv_kth7823_init(&enc, 0.5f) == KEEL_OK);

    /* First poll initializes without velocity spike. */
    TEST_ASSERT(drv_kth7823_poll(&enc, 0.001f) == KEEL_OK);
    TEST_ASSERT(enc.turns == 0);
    TEST_NEAR(enc.velocity_rad_s, 0.0f, 1e-6f);

    /* Forward wrap across 65535 -> 0 (+1000 counts). */
    ctx.raw_value = 464u;
    TEST_ASSERT(drv_kth7823_poll(&enc, 0.001f) == KEEL_OK);
    TEST_ASSERT(enc.turns == 1);
    TEST_ASSERT(enc.velocity_rad_s > 0.0f);

    /* Backward wrap across 0 -> 65535 (-1000 counts). */
    ctx.raw_value = 65000u;
    TEST_ASSERT(drv_kth7823_poll(&enc, 0.001f) == KEEL_OK);
    TEST_ASSERT(enc.turns == 0);

    /* Electrical angle check: single_turn = pi/14, pole_pairs = 14 -> elec = pi. */
    drv_kth7823_update_raw(&enc, (uint16_t)(65536u / 28u), 0.001f);
    float e_pos = drv_kth7823_elec_angle(&enc, 14u, 1, 0.0f);
    TEST_NEAR(e_pos, FOC_PI, 1e-2f);
    float e_neg = drv_kth7823_elec_angle(&enc, 14u, -1, 0.0f);
    TEST_NEAR(e_neg, FOC_PI, 1e-2f);
}

static void test_foc_pi_and_faults(void)
{
    foc_pi_t pi = {0};
    foc_pi_init(&pi, 1.0f, 100.0f, -5.0f, 5.0f);

    /* Push hard into positive saturation; integrator must not wind up above limit. */
    for (uint32_t i = 0u; i < 1000u; i++)
    {
        float out = foc_pi_step(&pi, 10.0f, 0.001f);
        TEST_NEAR(out, 5.0f, 1e-6f);
    }
    TEST_ASSERT(pi.integral <= 5.0f);

    /* Fault detection tests. */
    foc_params_t params = {0};
    foc_params_default_cba03(&params);
    foc_ctrl_t ctrl = {0};
    TEST_ASSERT(foc_ctrl_init(&ctrl, &params) == KEEL_OK);

    foc_meas_t meas = {
        .ia_raw = 0.0f,
        .ib_raw = 0.0f,
        .ic_raw = 0.0f,
        .v_bus = 65.0f, /* > 60 V OV threshold */
        .single_turn_rad = 0.0f,
        .mech_pos_rad = 0.0f,
        .mech_vel_rad_s = 0.0f,
    };
    foc_out_t out = {0};
    foc_ctrl_step(&ctrl, &meas, &out);
    TEST_ASSERT((ctrl.fault_mask & FOC_FAULT_OVERVOLTAGE) != 0u);
    TEST_ASSERT(!out.pwm_enable);

    foc_ctrl_clear_faults(&ctrl);
    TEST_ASSERT(ctrl.fault_mask == FOC_FAULT_NONE);

    /* Overcurrent check. */
    meas.v_bus = 24.0f;
    meas.ia_raw = 20.0f;
    foc_ctrl_step(&ctrl, &meas, &out);
    TEST_ASSERT((ctrl.fault_mask & FOC_FAULT_OVERCURRENT) != 0u);
}

static void test_foc_closed_loop_plant_sim(void)
{
    /* Simple RL + back-EMF + rotor inertia plant matching CBA03 parameters. */
    const float rs = 0.414f;
    const float ls = 45e-6f;
    const float kt = 0.032f;
    const float ke = 0.032f;
    const float j_rotor = 2.0e-5f;
    const float b_visc = 1.0e-4f;
    const float dt = 1.0f / 40000.0f;
    const float v_bus = 24.0f;
    const int8_t true_enc_dir = -1;
    const float true_zero_offset = 0.35f;

    foc_params_t params = {0};
    foc_params_default_cba03(&params);
    foc_ctrl_t ctrl = {0};
    TEST_ASSERT(foc_ctrl_init(&ctrl, &params) == KEEL_OK);

    /* 1. Test automatic alignment + direction + pole_pairs detection. */
    ctrl.params.pole_pairs =
        10u; /* Wrong initial value; align must recover 14 */
    TEST_ASSERT(foc_ctrl_set_mode(&ctrl, FOC_MODE_ALIGN, 0.0f, 0.0f) ==
                KEEL_OK);
    float mech_pos = true_zero_offset;
    float prev_te = 0.0f;
    float unwrapped_te = 0.0f;
    for (uint32_t k = 0u; k < 70000u; k++)
    {
        /* Simulate rotor following applied electrical angle vector. */
        float v_alpha =
            (ctrl.prev_da - (0.5f * (ctrl.prev_db + ctrl.prev_dc))) * v_bus *
            0.6667f;
        float v_beta = (ctrl.prev_db - ctrl.prev_dc) * v_bus * FOC_INV_SQRT3;
        if ((v_alpha * v_alpha + v_beta * v_beta) > 1e-4f)
        {
            float target_e = atan2f(v_beta, v_alpha);
            unwrapped_te += foc_wrap_pi(target_e - prev_te);
            prev_te = target_e;
            mech_pos = true_zero_offset +
                       ((float)true_enc_dir * (unwrapped_te / 14.0f));
        }
        foc_meas_t m = {
            .ia_raw = 0.0f,
            .ib_raw = 0.0f,
            .ic_raw = 0.0f,
            .v_bus = v_bus,
            .single_turn_rad = foc_wrap_2pi(mech_pos),
            .mech_pos_rad = mech_pos,
            .mech_vel_rad_s = 0.0f,
        };
        foc_out_t out = {0};
        foc_ctrl_step(&ctrl, &m, &out);
        if (ctrl.calibrated)
        {
            break;
        }
    }
    TEST_ASSERT(ctrl.calibrated);
    TEST_ASSERT(ctrl.params.pole_pairs == 14u);
    TEST_ASSERT(ctrl.params.enc_dir == true_enc_dir);
    TEST_NEAR(ctrl.params.zero_offset_rad, true_zero_offset, 0.01f);

    /* 2. Test closed-loop velocity control (target = +5.0 rad/s) on dynamic plant. */
    float id_sim = 0.0f;
    float iq_sim = 0.0f;
    float omega = 0.0f;
    mech_pos = true_zero_offset;

    TEST_ASSERT(foc_ctrl_set_mode(&ctrl, FOC_MODE_VELOCITY, 5.0f, 0.0f) ==
                KEEL_OK);
    for (uint32_t k = 0u; k < 20000u; k++) /* 0.5 s */
    {
        float theta_e = foc_wrap_2pi((float)true_enc_dir * 14.0f *
                                     (mech_pos - true_zero_offset));
        float s = 0.0f;
        float c = 0.0f;
        foc_sincos(theta_e, &s, &c);

        /* Convert plant (id, iq) -> (ia, ib, ic) for realistic FOC measurement input. */
        float i_alpha = 0.0f;
        float i_beta = 0.0f;
        foc_inv_park(id_sim, iq_sim, s, c, &i_alpha, &i_beta);
        float ia = i_alpha;
        float ib = (-0.5f * i_alpha) + (FOC_SQRT3_OVER_2 * i_beta);
        float ic = (-0.5f * i_alpha) - (FOC_SQRT3_OVER_2 * i_beta);

        foc_meas_t m = {
            .ia_raw = ia,
            .ib_raw = ib,
            .ic_raw = ic,
            .v_bus = v_bus,
            .single_turn_rad = foc_wrap_2pi(mech_pos),
            .mech_pos_rad = mech_pos,
            .mech_vel_rad_s = omega,
        };
        foc_out_t out = {0};
        foc_ctrl_step(&ctrl, &m, &out);

        /* Reconstruct applied dq voltages from SVPWM duties. */
        float va = out.da * v_bus;
        float vb = out.db * v_bus;
        float vc = out.dc * v_bus;
        float v_alpha = FOC_ONE_THIRD * ((2.0f * va) - vb - vc);
        float v_beta = FOC_INV_SQRT3 * (vb - vc);
        float vd = 0.0f;
        float vq = 0.0f;
        foc_park(v_alpha, v_beta, s, c, &vd, &vq);

        /* Forward Euler electrical + mechanical dynamics. */
        float dir_f = (float)true_enc_dir;
        id_sim += ((vd - (rs * id_sim)) / ls) * dt;
        iq_sim += ((vq - (rs * iq_sim) - (dir_f * ke * omega)) / ls) * dt;
        float torque = (dir_f * kt * iq_sim) - (b_visc * omega);
        omega += (torque / j_rotor) * dt;
        mech_pos += omega * dt;
    }
    TEST_NEAR(omega, 5.0f, 0.1f);
    TEST_NEAR(id_sim, 0.0f, 0.1f);

    /* 3. Test closed-loop position control (target = mech_pos + 1.0 rad). */
    float pos_target = mech_pos + 1.0f;
    TEST_ASSERT(foc_ctrl_set_mode(&ctrl, FOC_MODE_POSITION, pos_target, 0.0f) ==
                KEEL_OK);
    for (uint32_t k = 0u; k < 40000u; k++) /* 1.0 s */
    {
        float theta_e = foc_wrap_2pi((float)true_enc_dir * 14.0f *
                                     (mech_pos - true_zero_offset));
        float s = 0.0f;
        float c = 0.0f;
        foc_sincos(theta_e, &s, &c);

        float i_alpha = 0.0f;
        float i_beta = 0.0f;
        foc_inv_park(id_sim, iq_sim, s, c, &i_alpha, &i_beta);
        float ia = i_alpha;
        float ib = (-0.5f * i_alpha) + (FOC_SQRT3_OVER_2 * i_beta);
        float ic = (-0.5f * i_alpha) - (FOC_SQRT3_OVER_2 * i_beta);

        foc_meas_t m = {
            .ia_raw = ia,
            .ib_raw = ib,
            .ic_raw = ic,
            .v_bus = v_bus,
            .single_turn_rad = foc_wrap_2pi(mech_pos),
            .mech_pos_rad = mech_pos,
            .mech_vel_rad_s = omega,
        };
        foc_out_t out = {0};
        foc_ctrl_step(&ctrl, &m, &out);

        float va = out.da * v_bus;
        float vb = out.db * v_bus;
        float vc = out.dc * v_bus;
        float v_alpha = FOC_ONE_THIRD * ((2.0f * va) - vb - vc);
        float v_beta = FOC_INV_SQRT3 * (vb - vc);
        float vd = 0.0f;
        float vq = 0.0f;
        foc_park(v_alpha, v_beta, s, c, &vd, &vq);

        float dir_f = (float)true_enc_dir;
        id_sim += ((vd - (rs * id_sim)) / ls) * dt;
        iq_sim += ((vq - (rs * iq_sim) - (dir_f * ke * omega)) / ls) * dt;
        float torque = (dir_f * kt * iq_sim) - (b_visc * omega);
        omega += (torque / j_rotor) * dt;
        mech_pos += omega * dt;
    }
    TEST_NEAR(mech_pos, pos_target, 0.02f);
    TEST_NEAR(omega, 0.0f, 0.05f);
}

static void test_can_proto(void)
{
    uint8_t buf[CAN_PROTO_FRAME_LEN] = {0};

    can_proto_cmd_t cmd_in = {
        .opcode = (uint8_t)CAN_CMD_VELOCITY,
        .flags = 0x5Au,
        .param0 = -3.25f,
        .param1 = 0.45f,
    };
    can_proto_cmd_t cmd_out = {0};
    TEST_ASSERT(can_proto_encode_cmd(&cmd_in, buf) == KEEL_OK);
    TEST_ASSERT(can_proto_decode_cmd(buf, sizeof(buf), &cmd_out) == KEEL_OK);
    TEST_ASSERT(cmd_out.opcode == cmd_in.opcode);
    TEST_ASSERT(cmd_out.flags == cmd_in.flags);
    TEST_NEAR(cmd_out.param0, cmd_in.param0, 1e-6f);
    TEST_NEAR(cmd_out.param1, cmd_in.param1, 1e-3f);

    /* Reject bad length and bad opcode. */
    TEST_ASSERT(can_proto_decode_cmd(buf, 4u, &cmd_out) ==
                KEEL_ERR_INVALID_ARG);
    buf[0] = 0xFFu;
    TEST_ASSERT(can_proto_decode_cmd(buf, sizeof(buf), &cmd_out) ==
                KEEL_ERR_INVALID_ARG);

    /* Telemetry 0 round-trip. */
    can_proto_tlm0_t t0_in = {
        .mode = (uint8_t)FOC_MODE_CURRENT,
        .fault_mask = 0x02u,
        .v_bus = 24.125f,
        .iq_a = -1.234f,
        .vel_rad_s = 12.34f,
    };
    can_proto_tlm0_t t0_out = {0};
    TEST_ASSERT(can_proto_encode_tlm0(&t0_in, buf) == KEEL_OK);
    TEST_ASSERT(can_proto_decode_tlm0(buf, sizeof(buf), &t0_out) == KEEL_OK);
    TEST_ASSERT(t0_out.mode == t0_in.mode);
    TEST_ASSERT(t0_out.fault_mask == t0_in.fault_mask);
    TEST_NEAR(t0_out.v_bus, t0_in.v_bus, 0.002f);
    TEST_NEAR(t0_out.iq_a, t0_in.iq_a, 0.002f);
    TEST_NEAR(t0_out.vel_rad_s, t0_in.vel_rad_s, 0.02f);

    /* Telemetry 1 round-trip. */
    can_proto_tlm1_t t1_in = {
        .mech_pos_rad = -12.3456f,
        .enc_raw = 43210u,
        .id_a = 0.085f,
    };
    can_proto_tlm1_t t1_out = {0};
    TEST_ASSERT(can_proto_encode_tlm1(&t1_in, buf) == KEEL_OK);
    TEST_ASSERT(can_proto_decode_tlm1(buf, sizeof(buf), &t1_out) == KEEL_OK);
    TEST_NEAR(t1_out.mech_pos_rad, t1_in.mech_pos_rad, 1e-5f);
    TEST_ASSERT(t1_out.enc_raw == t1_in.enc_raw);
    TEST_NEAR(t1_out.id_a, t1_in.id_a, 0.002f);

    /* Diagnostic frame round-trip. */
    can_proto_diag_t d_in = {
        .ia_a = 1.111f,
        .ib_a = -0.555f,
        .ic_a = -0.556f,
        .isr_counter = 0xBEEFu,
    };
    can_proto_diag_t d_out = {0};
    TEST_ASSERT(can_proto_encode_diag(&d_in, buf) == KEEL_OK);
    TEST_ASSERT(can_proto_decode_diag(buf, sizeof(buf), &d_out) == KEEL_OK);
    TEST_NEAR(d_out.ia_a, d_in.ia_a, 0.002f);
    TEST_NEAR(d_out.ib_a, d_in.ib_a, 0.002f);
    TEST_NEAR(d_out.ic_a, d_in.ic_a, 0.002f);
    TEST_ASSERT(d_out.isr_counter == d_in.isr_counter);
}

int main(void)
{
    test_foc_math_trig_and_wrap();
    test_foc_math_transforms_and_svpwm();
    test_foc_math_kcl_reconstruct();
    test_kth7823_driver();
    test_foc_pi_and_faults();
    test_foc_closed_loop_plant_sim();
    test_can_proto();
    (void)printf("All FOC math/ctrl/encoder/CAN unit tests passed.\n");
    return 0;
}
