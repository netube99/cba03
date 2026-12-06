#include "app/app.h"
#include "app/app_common.h"
#include "bsp/bsp.h"

#include "core/err.h"
#include "core/log.h"
#include "core/osal.h"
#include "drivers/kth7823.h"
#include "drivers/led.h"
#include "middleware/can_proto.h"
#include "middleware/foc_ctrl.h"
#include "middleware/foc_math.h"

#define APP_LOOP_PERIOD_MS 10u
#define APP_SIM_PERIOD_MS 500u
#define APP_FAST_TLM_DIV 2u  /* 20 ms = 50 Hz (Encoder + Iq) */
#define APP_SLOW_TLM_DIV 10u /* 100 ms = 10 Hz (Heartbeat + Bus V/I) */

/* Rotor-side torque constant Kt [Nm/A] for ODrive torque <-> Iq mapping. */
#define APP_ROTOR_KT_NM_PER_A 0.032f
#define APP_INV_TWO_PI (1.0f / FOC_TWO_PI)

static drv_kth7823_t g_encoder = {0};
static foc_ctrl_t g_foc = {0};
static volatile float g_last_vbus = 0.0f;
static uint32_t g_ctrl_mode = CANSIMPLE_CTRL_VELOCITY;
static float g_input_pos_rad = 0.0f;
static float g_input_vel_rad_s = 0.0f;
static float g_input_torque_nm = 0.0f;

static void foc_fast_isr_cb(const bsp_motor_sample_t *sample,
                            bsp_motor_cmd_t *out_cmd)
{
    const float dt = g_foc.params.dt_fast_s;
    drv_kth7823_update_raw(&g_encoder, sample->enc_raw, dt);
    g_last_vbus = sample->v_bus;

    foc_meas_t meas = {
        .ia_raw = sample->ia_a,
        .ib_raw = sample->ib_a,
        .ic_raw = sample->ic_a,
        .v_bus = sample->v_bus,
        .single_turn_rad = g_encoder.single_turn_rad,
        .mech_pos_rad = g_encoder.mech_angle_rad,
        .mech_vel_rad_s = g_encoder.velocity_rad_s,
    };

    foc_out_t out = {0};
    foc_ctrl_step(&g_foc, &meas, &out);

    out_cmd->pwm_enable = out.pwm_enable;
    out_cmd->da = out.da;
    out_cmd->db = out.db;
    out_cmd->dc = out.dc;
}

static void send_canfd(uint8_t cmd_id, const uint8_t data[CANSIMPLE_FRAME_LEN])
{
    bsp_can_frame_t frame = {
        .id = CANSIMPLE_MAKE_ID(CANSIMPLE_DEFAULT_NODE_ID, cmd_id),
        .len = CANSIMPLE_FRAME_LEN,
        .is_fd = true,
        .brs = true,
        .is_rtr = false,
    };
    for (size_t i = 0u; i < CANSIMPLE_FRAME_LEN; i++)
    {
        frame.data[i] = data[i];
    }
    keel_err_t rc = bsp_can_send(&frame);
    UNUSED(rc);
}

static void send_heartbeat(void)
{
    cansimple_heartbeat_t hb = {0};
    uint32_t irq_state = osal_irq_save();
    hb.axis_error = g_foc.fault_mask;
    if (g_foc.mode == FOC_MODE_IDLE)
    {
        hb.axis_state = CANSIMPLE_STATE_IDLE;
    }
    else if (g_foc.mode == FOC_MODE_ALIGN)
    {
        hb.axis_state = CANSIMPLE_STATE_FULL_CALIBRATION_SEQUENCE;
    }
    else
    {
        hb.axis_state = CANSIMPLE_STATE_CLOSED_LOOP_CONTROL;
    }
    hb.flags = g_foc.calibrated ? 0x01u : 0x00u;
    osal_irq_restore(irq_state);

    uint8_t buf[CANSIMPLE_FRAME_LEN] = {0};
    if (cansimple_encode_heartbeat(&hb, buf) == KEEL_OK)
    {
        send_canfd(CANSIMPLE_CMD_HEARTBEAT, buf);
    }
}

static void send_encoder_estimates(void)
{
    cansimple_encoder_t enc = {0};
    uint32_t irq_state = osal_irq_save();
    enc.pos_turns = g_encoder.mech_angle_rad * APP_INV_TWO_PI;
    enc.vel_turns_s = g_encoder.velocity_rad_s * APP_INV_TWO_PI;
    osal_irq_restore(irq_state);

    uint8_t buf[CANSIMPLE_FRAME_LEN] = {0};
    if (cansimple_encode_encoder(&enc, buf) == KEEL_OK)
    {
        send_canfd(CANSIMPLE_CMD_GET_ENCODER_ESTIMATES, buf);
    }
}

static void send_encoder_count(void)
{
    uint16_t raw_sec = 0u;
    keel_err_t sec_err = bsp_motor_read_sec_encoder(&raw_sec);
    uint32_t irq_state = osal_irq_save();
    uint16_t raw_pri = g_encoder.raw;
    osal_irq_restore(irq_state);

    cansimple_enc_count_t cnt = {
        .shadow_count = (int32_t)raw_pri,
        .count_in_cpr = (sec_err == KEEL_OK) ? (int32_t)raw_sec : -1,
    };
    uint8_t buf[CANSIMPLE_FRAME_LEN] = {0};
    if (cansimple_encode_enc_count(&cnt, buf) == KEEL_OK)
    {
        send_canfd(CANSIMPLE_CMD_GET_ENCODER_COUNT, buf);
    }
}

static void send_iq(void)
{
    cansimple_iq_t iq = {0};
    uint32_t irq_state = osal_irq_save();
    iq.iq_setpoint_a = g_foc.iq_ref;
    iq.iq_measured_a = g_foc.iq;
    osal_irq_restore(irq_state);

    uint8_t buf[CANSIMPLE_FRAME_LEN] = {0};
    if (cansimple_encode_iq(&iq, buf) == KEEL_OK)
    {
        send_canfd(CANSIMPLE_CMD_GET_IQ, buf);
    }
}

static void send_bus_vi(void)
{
    cansimple_bus_vi_t vi = {0};
    uint32_t irq_state = osal_irq_save();
    vi.bus_voltage_v = g_last_vbus;
    if (g_last_vbus > 1.0f)
    {
        float p_elec = (g_foc.vd * g_foc.id) + (g_foc.vq * g_foc.iq);
        vi.bus_current_a = (1.5f * p_elec) / g_last_vbus;
    }
    osal_irq_restore(irq_state);

    uint8_t buf[CANSIMPLE_FRAME_LEN] = {0};
    if (cansimple_encode_bus_vi(&vi, buf) == KEEL_OK)
    {
        send_canfd(CANSIMPLE_CMD_GET_BUS_VOLT_CURR, buf);
    }
}

static void send_torques(void)
{
    cansimple_torques_t trq = {0};
    uint32_t irq_state = osal_irq_save();
    float sign = (g_foc.params.enc_dir < 0) ? -1.0f : 1.0f;
    trq.torque_target_nm = sign * g_foc.iq_ref * APP_ROTOR_KT_NM_PER_A;
    trq.torque_estimate_nm = sign * g_foc.iq * APP_ROTOR_KT_NM_PER_A;
    osal_irq_restore(irq_state);

    uint8_t buf[CANSIMPLE_FRAME_LEN] = {0};
    if (cansimple_encode_torques(&trq, buf) == KEEL_OK)
    {
        send_canfd(CANSIMPLE_CMD_GET_TORQUES, buf);
    }
}

static void apply_closed_loop_mode_locked(void)
{
    keel_err_t rc = KEEL_OK;
    if (g_ctrl_mode == CANSIMPLE_CTRL_TORQUE)
    {
        float sign = (g_foc.params.enc_dir < 0) ? -1.0f : 1.0f;
        float iq_cmd = sign * (g_input_torque_nm / APP_ROTOR_KT_NM_PER_A);
        rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_CURRENT, iq_cmd, 0.0f);
    }
    else if (g_ctrl_mode == CANSIMPLE_CTRL_POSITION)
    {
        rc =
            foc_ctrl_set_mode(&g_foc, FOC_MODE_POSITION, g_input_pos_rad, 0.0f);
    }
    else
    {
        rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_VELOCITY, g_input_vel_rad_s,
                               0.0f);
    }
    UNUSED(rc);
}

static bool is_closed_loop_locked(void)
{
    return (g_foc.mode == FOC_MODE_CURRENT) ||
           (g_foc.mode == FOC_MODE_VELOCITY) ||
           (g_foc.mode == FOC_MODE_POSITION);
}

static void handle_can_rx(void)
{
    bsp_can_frame_t frame = {0};
    while (bsp_can_recv(&frame))
    {
        cansimple_rx_t rx = {0};
        if (cansimple_decode_rx(CANSIMPLE_DEFAULT_NODE_ID, frame.id, frame.data,
                                frame.len, frame.is_rtr, &rx) != KEEL_OK)
        {
            continue;
        }

        if (rx.cmd_id == CANSIMPLE_CMD_GET_ENCODER_ESTIMATES)
        {
            send_encoder_estimates();
            continue;
        }
        if (rx.cmd_id == CANSIMPLE_CMD_GET_ENCODER_COUNT)
        {
            send_encoder_count();
            continue;
        }
        if (rx.cmd_id == CANSIMPLE_CMD_GET_IQ)
        {
            send_iq();
            continue;
        }
        if (rx.cmd_id == CANSIMPLE_CMD_GET_BUS_VOLT_CURR)
        {
            send_bus_vi();
            continue;
        }
        if (rx.cmd_id == CANSIMPLE_CMD_GET_TORQUES)
        {
            send_torques();
            continue;
        }

        uint32_t irq_state = osal_irq_save();
        keel_err_t rc = KEEL_OK;
        switch (rx.cmd_id)
        {
        case CANSIMPLE_CMD_ESTOP:
            rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_IDLE, 0.0f, 0.0f);
            break;

        case CANSIMPLE_CMD_CLEAR_ERRORS:
            foc_ctrl_clear_faults(&g_foc);
            break;

        case CANSIMPLE_CMD_SET_AXIS_STATE:
            if (rx.u32_a == CANSIMPLE_STATE_IDLE)
            {
                rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_IDLE, 0.0f, 0.0f);
            }
            else if ((rx.u32_a == CANSIMPLE_STATE_FULL_CALIBRATION_SEQUENCE) ||
                     (rx.u32_a == CANSIMPLE_STATE_ENCODER_OFFSET_CALIBRATION))
            {
                rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_ALIGN, 0.0f, 0.0f);
            }
            else if (rx.u32_a == CANSIMPLE_STATE_CLOSED_LOOP_CONTROL)
            {
                g_input_pos_rad = g_encoder.mech_angle_rad;
                apply_closed_loop_mode_locked();
            }
            else
            {
                /* Unsupported axis state ignored. */
            }
            break;

        case CANSIMPLE_CMD_SET_CONTROLLER_MODE:
            if ((rx.u32_a == CANSIMPLE_CTRL_TORQUE) ||
                (rx.u32_a == CANSIMPLE_CTRL_VELOCITY) ||
                (rx.u32_a == CANSIMPLE_CTRL_POSITION))
            {
                g_ctrl_mode = rx.u32_a;
                if (is_closed_loop_locked())
                {
                    apply_closed_loop_mode_locked();
                }
            }
            break;

        case CANSIMPLE_CMD_SET_INPUT_POS:
            g_input_pos_rad = rx.f32_a * FOC_TWO_PI;
            if (is_closed_loop_locked() &&
                (g_ctrl_mode == CANSIMPLE_CTRL_POSITION))
            {
                apply_closed_loop_mode_locked();
            }
            break;

        case CANSIMPLE_CMD_SET_INPUT_VEL:
            g_input_vel_rad_s = rx.f32_a * FOC_TWO_PI;
            if (is_closed_loop_locked() &&
                (g_ctrl_mode == CANSIMPLE_CTRL_VELOCITY))
            {
                apply_closed_loop_mode_locked();
            }
            break;

        case CANSIMPLE_CMD_SET_INPUT_TORQUE:
            g_input_torque_nm = rx.f32_a;
            if (is_closed_loop_locked() &&
                (g_ctrl_mode == CANSIMPLE_CTRL_TORQUE))
            {
                apply_closed_loop_mode_locked();
            }
            break;

        case CANSIMPLE_CMD_SET_LIMITS:
            g_foc.params.vel_limit_rad_s =
                foc_clampf(rx.f32_a * FOC_TWO_PI, 1.0f, 220.0f);
            g_foc.params.i_limit_a = foc_clampf(rx.f32_b, 0.5f, 6.0f);
            g_foc.pi_vel.out_min = -g_foc.params.i_limit_a;
            g_foc.pi_vel.out_max = g_foc.params.i_limit_a;
            break;

        default:
            break;
        }
        UNUSED(rc);
        osal_irq_restore(irq_state);
    }
}

int app_run(uint32_t max_cycles)
{
    keel_err_t err = app_boot_stages_1_to_3();
    if (err != KEEL_OK)
    {
        return (int)err;
    }

    err = drv_kth7823_init(&g_encoder, 0.005f);
    if (err != KEEL_OK)
    {
        return (int)err;
    }

    foc_params_t params = {0};
    foc_params_default_cba03(&params);
    err = foc_ctrl_init(&g_foc, &params);
    if (err != KEEL_OK)
    {
        return (int)err;
    }

    err = bsp_motor_start(foc_fast_isr_cb);
    if (err != KEEL_OK)
    {
        return (int)err;
    }

    drv_led_t *hb_led = bsp_heartbeat_led();
    uint32_t period_ms =
        (max_cycles == 0u) ? APP_LOOP_PERIOD_MS : APP_SIM_PERIOD_MS;
    LOG_I(APP_TAG, "[Stage 4] CBA03 FOC CANSimple FD active (period=%lu ms)",
          (unsigned long)period_ms);

    uint32_t cycle = 0u;
    uint32_t last_wake_ms = osal_get_tick_ms();
    while ((max_cycles == 0u) || (cycle < max_cycles))
    {
        cycle++;
        bsp_watchdog_kick();
        bsp_can_poll_recovery();
        handle_can_rx();

        if ((cycle % APP_FAST_TLM_DIV) == 0u)
        {
            send_encoder_estimates();
            send_iq();
        }
        if ((cycle % APP_SLOW_TLM_DIV) == 0u)
        {
            send_heartbeat();
            send_bus_vi();
            send_encoder_count();
        }

        if ((hb_led != NULL) && ((cycle % 50u) == 0u))
        {
            keel_err_t led_rc = drv_led_toggle(hb_led);
            UNUSED(led_rc);
        }

        osal_delay_until(&last_wake_ms, period_ms);
    }

    bsp_motor_stop();
    LOG_I(APP_TAG, "Completed %lu cycles, exiting cleanly",
          (unsigned long)cycle);
    return 0;
}
