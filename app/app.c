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

#define APP_LOOP_PERIOD_MS 10u
#define APP_SIM_PERIOD_MS 500u
#define APP_TLM_DIV 2u   /* 20 ms = 50 Hz */
#define APP_DIAG_DIV 10u /* 100 ms = 10 Hz */

static drv_kth7823_t g_encoder = {0};
static foc_ctrl_t g_foc = {0};
static volatile float g_last_vbus = 0.0f;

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

static void handle_can_rx(void)
{
    bsp_can_frame_t rx = {0};
    while (bsp_can_recv(&rx))
    {
        if (rx.id != CAN_PROTO_ID_CMD)
        {
            continue;
        }

        can_proto_cmd_t cmd = {0};
        if (can_proto_decode_cmd(rx.data, rx.len, &cmd) != KEEL_OK)
        {
            continue;
        }

        uint32_t irq_state = osal_irq_save();
        keel_err_t rc = KEEL_OK;
        if (cmd.opcode == (uint8_t)CAN_CMD_CLEAR_FAULT)
        {
            foc_ctrl_clear_faults(&g_foc);
        }
        else if (cmd.opcode == (uint8_t)CAN_CMD_IDLE)
        {
            rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_IDLE, 0.0f, 0.0f);
        }
        else if (cmd.opcode == (uint8_t)CAN_CMD_ALIGN)
        {
            rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_ALIGN, 0.0f, 0.0f);
        }
        else if (cmd.opcode == (uint8_t)CAN_CMD_OPENLOOP)
        {
            rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_OPENLOOP, cmd.param0,
                                   cmd.param1);
        }
        else if (cmd.opcode == (uint8_t)CAN_CMD_CURRENT)
        {
            rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_CURRENT, cmd.param0, 0.0f);
        }
        else if (cmd.opcode == (uint8_t)CAN_CMD_VELOCITY)
        {
            rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_VELOCITY, cmd.param0, 0.0f);
        }
        else if (cmd.opcode == (uint8_t)CAN_CMD_POSITION)
        {
            rc = foc_ctrl_set_mode(&g_foc, FOC_MODE_POSITION, cmd.param0, 0.0f);
        }
        else
        {
            /* Unknown opcode ignored. */
        }
        UNUSED(rc);
        osal_irq_restore(irq_state);
    }
}

static void publish_can_telemetry(bool send_diag)
{
    can_proto_tlm0_t tlm0 = {0};
    can_proto_tlm1_t tlm1 = {0};
    can_proto_diag_t diag = {0};

    uint32_t irq_state = osal_irq_save();
    tlm0.mode = (uint8_t)g_foc.mode;
    tlm0.fault_mask = (uint8_t)(g_foc.fault_mask & 0xFFu);
    tlm0.v_bus = g_last_vbus;
    tlm0.iq_a = g_foc.iq;
    tlm0.vel_rad_s = g_encoder.velocity_rad_s;

    tlm1.mech_pos_rad = g_encoder.mech_angle_rad;
    tlm1.enc_raw = g_encoder.raw;
    tlm1.id_a = g_foc.id;

    diag.ia_a = g_foc.ia;
    diag.ib_a = g_foc.ib;
    diag.ic_a = g_foc.ic;
    diag.isr_counter = (uint16_t)(bsp_motor_isr_count() >> 8u);
    osal_irq_restore(irq_state);

    bsp_can_frame_t frame = {.len = CAN_PROTO_FRAME_LEN};
    keel_err_t tx_rc = KEEL_OK;
    if (can_proto_encode_tlm0(&tlm0, frame.data) == KEEL_OK)
    {
        frame.id = CAN_PROTO_ID_TLM0;
        tx_rc = bsp_can_send(&frame);
    }
    if (can_proto_encode_tlm1(&tlm1, frame.data) == KEEL_OK)
    {
        frame.id = CAN_PROTO_ID_TLM1;
        tx_rc = bsp_can_send(&frame);
    }
    if (send_diag && (can_proto_encode_diag(&diag, frame.data) == KEEL_OK))
    {
        frame.id = CAN_PROTO_ID_DIAG;
        tx_rc = bsp_can_send(&frame);
    }
    UNUSED(tx_rc);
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
    LOG_I(APP_TAG, "[Stage 4] CBA03 FOC loop active (period=%lu ms)",
          (unsigned long)period_ms);

    uint32_t cycle = 0u;
    uint32_t last_wake_ms = osal_get_tick_ms();
    while ((max_cycles == 0u) || (cycle < max_cycles))
    {
        cycle++;
        bsp_watchdog_kick();
        bsp_can_poll_recovery();
        handle_can_rx();

        if ((cycle % APP_TLM_DIV) == 0u)
        {
            publish_can_telemetry((cycle % APP_DIAG_DIV) == 0u);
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
