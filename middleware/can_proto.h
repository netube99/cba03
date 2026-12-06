#ifndef MIDDLEWARE_CAN_PROTO_H
#define MIDDLEWARE_CAN_PROTO_H

#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define CAN_PROTO_ID_CMD 0x100u
#define CAN_PROTO_ID_TLM0 0x200u
#define CAN_PROTO_ID_TLM1 0x201u
#define CAN_PROTO_ID_DIAG 0x202u

#define CAN_PROTO_FRAME_LEN 8u

typedef enum
{
    CAN_CMD_IDLE = 0u,
    CAN_CMD_CLEAR_FAULT = 1u,
    CAN_CMD_ALIGN = 2u,
    CAN_CMD_OPENLOOP = 3u,
    CAN_CMD_CURRENT = 4u,
    CAN_CMD_VELOCITY = 5u,
    CAN_CMD_POSITION = 6u,
} can_proto_cmd_op_t;

typedef struct
{
    uint8_t opcode;
    uint8_t flags;
    float param0;
    float param1;
} can_proto_cmd_t;

typedef struct
{
    uint8_t mode;
    uint8_t fault_mask;
    float v_bus;
    float iq_a;
    float vel_rad_s;
} can_proto_tlm0_t;

typedef struct
{
    float mech_pos_rad;
    uint16_t enc_raw;
    float id_a;
} can_proto_tlm1_t;

typedef struct
{
    float ia_a;
    float ib_a;
    float ic_a;
    uint16_t isr_counter;
} can_proto_diag_t;

/**
 * @brief Encode a command into an 8-byte Classic CAN payload.
 */
CORE_NODISCARD keel_err_t can_proto_encode_cmd(
    const can_proto_cmd_t *cmd, uint8_t out_data[CAN_PROTO_FRAME_LEN]);

/**
 * @brief Decode an 8-byte Classic CAN payload into a command struct.
 */
CORE_NODISCARD keel_err_t can_proto_decode_cmd(const uint8_t *data, size_t len,
                                               can_proto_cmd_t *out_cmd);

/**
 * @brief Encode telemetry frame 0 (mode, faults, Vbus, Iq, velocity).
 */
CORE_NODISCARD keel_err_t can_proto_encode_tlm0(
    const can_proto_tlm0_t *tlm, uint8_t out_data[CAN_PROTO_FRAME_LEN]);

/**
 * @brief Decode telemetry frame 0.
 */
CORE_NODISCARD keel_err_t can_proto_decode_tlm0(const uint8_t *data, size_t len,
                                                can_proto_tlm0_t *out_tlm);

/**
 * @brief Encode telemetry frame 1 (mech_pos, enc_raw, Id).
 */
CORE_NODISCARD keel_err_t can_proto_encode_tlm1(
    const can_proto_tlm1_t *tlm, uint8_t out_data[CAN_PROTO_FRAME_LEN]);

/**
 * @brief Decode telemetry frame 1.
 */
CORE_NODISCARD keel_err_t can_proto_decode_tlm1(const uint8_t *data, size_t len,
                                                can_proto_tlm1_t *out_tlm);

/**
 * @brief Encode diagnostic frame (Ia, Ib, Ic, rolling ISR counter).
 */
CORE_NODISCARD keel_err_t can_proto_encode_diag(
    const can_proto_diag_t *diag, uint8_t out_data[CAN_PROTO_FRAME_LEN]);

/**
 * @brief Decode diagnostic frame.
 */
CORE_NODISCARD keel_err_t can_proto_decode_diag(const uint8_t *data, size_t len,
                                                can_proto_diag_t *out_diag);

#ifdef __cplusplus
}
#endif

#endif /* MIDDLEWARE_CAN_PROTO_H */
