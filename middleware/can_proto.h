#ifndef MIDDLEWARE_CAN_PROTO_H
#define MIDDLEWARE_CAN_PROTO_H

#include <stdbool.h>
#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* Standard ODrive CANSimple over CAN FD (11-bit ID = (node_id << 5) | cmd_id). */
#define CANSIMPLE_DEFAULT_NODE_ID 0u
#define CANSIMPLE_FRAME_LEN 8u

#define CANSIMPLE_MAKE_ID(node_id, cmd_id) \
    ((((uint32_t)(node_id) & 0x3Fu) << 5u) | ((uint32_t)(cmd_id) & 0x1Fu))
#define CANSIMPLE_NODE_ID(arb_id) ((uint8_t)(((arb_id) >> 5u) & 0x3Fu))
#define CANSIMPLE_CMD_ID(arb_id) ((uint8_t)((arb_id) & 0x1Fu))

/* Standard ODrive CANSimple command IDs. */
#define CANSIMPLE_CMD_HEARTBEAT 0x01u
#define CANSIMPLE_CMD_ESTOP 0x02u
#define CANSIMPLE_CMD_SET_AXIS_STATE 0x07u
#define CANSIMPLE_CMD_GET_ENCODER_ESTIMATES 0x09u
#define CANSIMPLE_CMD_GET_ENCODER_COUNT 0x0Au
#define CANSIMPLE_CMD_SET_CONTROLLER_MODE 0x0Bu
#define CANSIMPLE_CMD_SET_INPUT_POS 0x0Cu
#define CANSIMPLE_CMD_SET_INPUT_VEL 0x0Du
#define CANSIMPLE_CMD_SET_INPUT_TORQUE 0x0Eu
#define CANSIMPLE_CMD_SET_LIMITS 0x0Fu
#define CANSIMPLE_CMD_GET_IQ 0x14u
#define CANSIMPLE_CMD_GET_BUS_VOLT_CURR 0x17u
#define CANSIMPLE_CMD_CLEAR_ERRORS 0x18u
#define CANSIMPLE_CMD_GET_TORQUES 0x1Cu

/* Standard ODrive Axis States. */
#define CANSIMPLE_STATE_UNDEFINED 0u
#define CANSIMPLE_STATE_IDLE 1u
#define CANSIMPLE_STATE_FULL_CALIBRATION_SEQUENCE 3u
#define CANSIMPLE_STATE_ENCODER_OFFSET_CALIBRATION 7u
#define CANSIMPLE_STATE_CLOSED_LOOP_CONTROL 8u

/* Standard ODrive Control Modes. */
#define CANSIMPLE_CTRL_TORQUE 1u
#define CANSIMPLE_CTRL_VELOCITY 2u
#define CANSIMPLE_CTRL_POSITION 3u

/* Standard ODrive Input Modes. */
#define CANSIMPLE_INPUT_PASSTHROUGH 1u

typedef struct
{
    uint8_t cmd_id;
    uint32_t u32_a; /* requested_state / control_mode */
    uint32_t u32_b; /* input_mode */
    float f32_a;    /* pos [turns] / vel [turns/s] / torque [Nm] / vel_limit */
    float f32_b;    /* vel_ff / torque_ff / current_limit [A] */
    float f32_c;    /* torque_ff for Set_Input_Pos */
} cansimple_rx_t;

typedef struct
{
    uint32_t axis_error;
    uint8_t axis_state;
    uint8_t flags;
} cansimple_heartbeat_t;

typedef struct
{
    float pos_turns;
    float vel_turns_s;
} cansimple_encoder_t;

typedef struct
{
    int32_t shadow_count;
    int32_t count_in_cpr;
} cansimple_enc_count_t;

typedef struct
{
    float iq_setpoint_a;
    float iq_measured_a;
} cansimple_iq_t;

typedef struct
{
    float bus_voltage_v;
    float bus_current_a;
} cansimple_bus_vi_t;

typedef struct
{
    float torque_target_nm;
    float torque_estimate_nm;
} cansimple_torques_t;

/**
 * @brief Decode an incoming ODrive CANSimple frame addressed to expected_node_id.
 */
CORE_NODISCARD keel_err_t cansimple_decode_rx(uint8_t expected_node_id, uint32_t arb_id,
                                              const uint8_t *data, size_t len, bool is_rtr,
                                              cansimple_rx_t *out_rx);

/**
 * @brief Encode Heartbeat (0x01) payload.
 */
CORE_NODISCARD keel_err_t cansimple_encode_heartbeat(const cansimple_heartbeat_t *hb,
                                                     uint8_t out_data[CANSIMPLE_FRAME_LEN]);

/**
 * @brief Encode Get_Encoder_Estimates (0x09) payload.
 */
CORE_NODISCARD keel_err_t cansimple_encode_encoder(const cansimple_encoder_t *enc,
                                                   uint8_t out_data[CANSIMPLE_FRAME_LEN]);

/**
 * @brief Encode Get_Encoder_Count (0x0A) payload (primary & secondary raw counts).
 */
CORE_NODISCARD keel_err_t cansimple_encode_enc_count(const cansimple_enc_count_t *cnt,
                                                     uint8_t out_data[CANSIMPLE_FRAME_LEN]);

/**
 * @brief Encode Get_Iq (0x14) payload.
 */
CORE_NODISCARD keel_err_t cansimple_encode_iq(const cansimple_iq_t *iq,
                                              uint8_t out_data[CANSIMPLE_FRAME_LEN]);

/**
 * @brief Encode Get_Bus_Voltage_Current (0x17) payload.
 */
CORE_NODISCARD keel_err_t cansimple_encode_bus_vi(const cansimple_bus_vi_t *vi,
                                                  uint8_t out_data[CANSIMPLE_FRAME_LEN]);

/**
 * @brief Encode Get_Torques (0x1C) payload.
 */
CORE_NODISCARD keel_err_t cansimple_encode_torques(const cansimple_torques_t *trq,
                                                   uint8_t out_data[CANSIMPLE_FRAME_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* MIDDLEWARE_CAN_PROTO_H */
