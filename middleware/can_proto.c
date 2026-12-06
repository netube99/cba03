#include "middleware/can_proto.h"

#include <stddef.h>
#include <string.h>

static void pack_u16_le(uint8_t *dst, uint16_t val)
{
    dst[0] = (uint8_t)((uint32_t)val & 0xFFu);
    dst[1] = (uint8_t)(((uint32_t)val >> 8u) & 0xFFu);
}

static uint16_t unpack_u16_le(const uint8_t *src)
{
    uint16_t lo = (uint16_t)src[0];
    uint16_t hi = (uint16_t)((uint16_t)src[1] << 8u);
    return (uint16_t)(lo | hi);
}

static void pack_f32_le(uint8_t *dst, float val)
{
    uint32_t bits = 0u;
    memcpy(&bits, &val, sizeof(bits));
    dst[0] = (uint8_t)(bits & 0xFFu);
    dst[1] = (uint8_t)((bits >> 8u) & 0xFFu);
    dst[2] = (uint8_t)((bits >> 16u) & 0xFFu);
    dst[3] = (uint8_t)((bits >> 24u) & 0xFFu);
}

static float unpack_f32_le(const uint8_t *src)
{
    uint32_t bits = ((uint32_t)src[0]) | ((uint32_t)src[1] << 8u) |
                    ((uint32_t)src[2] << 16u) | ((uint32_t)src[3] << 24u);
    float val = 0.0f;
    memcpy(&val, &bits, sizeof(val));
    return val;
}

static int16_t clamp_to_i16(float val)
{
    if (val >= 32767.0f)
    {
        return 32767;
    }
    if (val <= -32768.0f)
    {
        return -32768;
    }
    return (int16_t)val;
}

static uint16_t clamp_to_u16(float val)
{
    if (val <= 0.0f)
    {
        return 0u;
    }
    if (val >= 65535.0f)
    {
        return 65535u;
    }
    return (uint16_t)val;
}

keel_err_t can_proto_encode_cmd(const can_proto_cmd_t *cmd,
                                uint8_t out_data[CAN_PROTO_FRAME_LEN])
{
    if ((cmd == NULL) || (out_data == NULL) ||
        (cmd->opcode > (uint8_t)CAN_CMD_POSITION))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    out_data[0] = cmd->opcode;
    out_data[1] = cmd->flags;
    pack_f32_le(&out_data[2], cmd->param0);
    int16_t p1_milli = clamp_to_i16(cmd->param1 * 1000.0f);
    pack_u16_le(&out_data[6], (uint16_t)p1_milli);

    return KEEL_OK;
}

keel_err_t can_proto_decode_cmd(const uint8_t *data, size_t len,
                                can_proto_cmd_t *out_cmd)
{
    if ((data == NULL) || (out_cmd == NULL) || (len != CAN_PROTO_FRAME_LEN))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (data[0] > (uint8_t)CAN_CMD_POSITION)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    out_cmd->opcode = data[0];
    out_cmd->flags = data[1];
    out_cmd->param0 = unpack_f32_le(&data[2]);
    int16_t p1_milli = (int16_t)unpack_u16_le(&data[6]);
    out_cmd->param1 = (float)p1_milli * 0.001f;

    return KEEL_OK;
}

keel_err_t can_proto_encode_tlm0(const can_proto_tlm0_t *tlm,
                                 uint8_t out_data[CAN_PROTO_FRAME_LEN])
{
    if ((tlm == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    out_data[0] = tlm->mode;
    out_data[1] = tlm->fault_mask;
    pack_u16_le(&out_data[2], clamp_to_u16(tlm->v_bus * 1000.0f));
    pack_u16_le(&out_data[4], (uint16_t)clamp_to_i16(tlm->iq_a * 1000.0f));
    pack_u16_le(&out_data[6], (uint16_t)clamp_to_i16(tlm->vel_rad_s * 100.0f));

    return KEEL_OK;
}

keel_err_t can_proto_decode_tlm0(const uint8_t *data, size_t len,
                                 can_proto_tlm0_t *out_tlm)
{
    if ((data == NULL) || (out_tlm == NULL) || (len != CAN_PROTO_FRAME_LEN))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    out_tlm->mode = data[0];
    out_tlm->fault_mask = data[1];
    out_tlm->v_bus = (float)unpack_u16_le(&data[2]) * 0.001f;
    out_tlm->iq_a = (float)(int16_t)unpack_u16_le(&data[4]) * 0.001f;
    out_tlm->vel_rad_s = (float)(int16_t)unpack_u16_le(&data[6]) * 0.01f;

    return KEEL_OK;
}

keel_err_t can_proto_encode_tlm1(const can_proto_tlm1_t *tlm,
                                 uint8_t out_data[CAN_PROTO_FRAME_LEN])
{
    if ((tlm == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pack_f32_le(&out_data[0], tlm->mech_pos_rad);
    pack_u16_le(&out_data[4], tlm->enc_raw);
    pack_u16_le(&out_data[6], (uint16_t)clamp_to_i16(tlm->id_a * 1000.0f));

    return KEEL_OK;
}

keel_err_t can_proto_decode_tlm1(const uint8_t *data, size_t len,
                                 can_proto_tlm1_t *out_tlm)
{
    if ((data == NULL) || (out_tlm == NULL) || (len != CAN_PROTO_FRAME_LEN))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    out_tlm->mech_pos_rad = unpack_f32_le(&data[0]);
    out_tlm->enc_raw = unpack_u16_le(&data[4]);
    out_tlm->id_a = (float)(int16_t)unpack_u16_le(&data[6]) * 0.001f;

    return KEEL_OK;
}

keel_err_t can_proto_encode_diag(const can_proto_diag_t *diag,
                                 uint8_t out_data[CAN_PROTO_FRAME_LEN])
{
    if ((diag == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pack_u16_le(&out_data[0], (uint16_t)clamp_to_i16(diag->ia_a * 1000.0f));
    pack_u16_le(&out_data[2], (uint16_t)clamp_to_i16(diag->ib_a * 1000.0f));
    pack_u16_le(&out_data[4], (uint16_t)clamp_to_i16(diag->ic_a * 1000.0f));
    pack_u16_le(&out_data[6], diag->isr_counter);

    return KEEL_OK;
}

keel_err_t can_proto_decode_diag(const uint8_t *data, size_t len,
                                 can_proto_diag_t *out_diag)
{
    if ((data == NULL) || (out_diag == NULL) || (len != CAN_PROTO_FRAME_LEN))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    out_diag->ia_a = (float)(int16_t)unpack_u16_le(&data[0]) * 0.001f;
    out_diag->ib_a = (float)(int16_t)unpack_u16_le(&data[2]) * 0.001f;
    out_diag->ic_a = (float)(int16_t)unpack_u16_le(&data[4]) * 0.001f;
    out_diag->isr_counter = unpack_u16_le(&data[6]);

    return KEEL_OK;
}
