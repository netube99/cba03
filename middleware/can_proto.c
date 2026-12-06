#include "middleware/can_proto.h"

#include <stddef.h>
#include <string.h>

static void pack_u32_le(uint8_t *dst, uint32_t val)
{
    dst[0] = (uint8_t)(val & 0xFFu);
    dst[1] = (uint8_t)((val >> 8u) & 0xFFu);
    dst[2] = (uint8_t)((val >> 16u) & 0xFFu);
    dst[3] = (uint8_t)((val >> 24u) & 0xFFu);
}

static uint32_t unpack_u32_le(const uint8_t *src)
{
    return ((uint32_t)src[0]) | ((uint32_t)src[1] << 8u) |
           ((uint32_t)src[2] << 16u) | ((uint32_t)src[3] << 24u);
}

static int16_t unpack_i16_le(const uint8_t *src)
{
    uint32_t lo = (uint32_t)src[0];
    uint32_t hi = (uint32_t)src[1] << 8u;
    return (int16_t)(uint16_t)(lo | hi);
}

static void pack_f32_le(uint8_t *dst, float val)
{
    uint32_t bits = 0u;
    memcpy(&bits, &val, sizeof(bits));
    pack_u32_le(dst, bits);
}

static float unpack_f32_le(const uint8_t *src)
{
    uint32_t bits = unpack_u32_le(src);
    float val = 0.0f;
    memcpy(&val, &bits, sizeof(val));
    return val;
}

keel_err_t cansimple_decode_rx(uint8_t expected_node_id, uint32_t arb_id,
                               const uint8_t *data, size_t len, bool is_rtr,
                               cansimple_rx_t *out_rx)
{
    if ((out_rx == NULL) || ((data == NULL) && (len > 0u)))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (CANSIMPLE_NODE_ID(arb_id) != (expected_node_id & 0x3Fu))
    {
        return KEEL_ERR_NOT_FOUND;
    }

    memset(out_rx, 0, sizeof(*out_rx));
    uint8_t cmd = CANSIMPLE_CMD_ID(arb_id);
    out_rx->cmd_id = cmd;

    if (is_rtr)
    {
        return KEEL_OK;
    }

    switch (cmd)
    {
    case CANSIMPLE_CMD_ESTOP:
    case CANSIMPLE_CMD_CLEAR_ERRORS:
        return KEEL_OK;

    case CANSIMPLE_CMD_SET_AXIS_STATE:
        if (len < 4u)
        {
            return KEEL_ERR_INVALID_ARG;
        }
        out_rx->u32_a = unpack_u32_le(&data[0]);
        return KEEL_OK;

    case CANSIMPLE_CMD_SET_CONTROLLER_MODE:
        if (len < 8u)
        {
            return KEEL_ERR_INVALID_ARG;
        }
        out_rx->u32_a = unpack_u32_le(&data[0]);
        out_rx->u32_b = unpack_u32_le(&data[4]);
        return KEEL_OK;

    case CANSIMPLE_CMD_SET_INPUT_POS:
        if (len < 4u)
        {
            return KEEL_ERR_INVALID_ARG;
        }
        out_rx->f32_a = unpack_f32_le(&data[0]);
        if (len >= 6u)
        {
            out_rx->f32_b = (float)unpack_i16_le(&data[4]) * 0.001f;
        }
        if (len >= 8u)
        {
            out_rx->f32_c = (float)unpack_i16_le(&data[6]) * 0.001f;
        }
        return KEEL_OK;

    case CANSIMPLE_CMD_SET_INPUT_VEL:
        if (len < 4u)
        {
            return KEEL_ERR_INVALID_ARG;
        }
        out_rx->f32_a = unpack_f32_le(&data[0]);
        if (len >= 8u)
        {
            out_rx->f32_b = unpack_f32_le(&data[4]);
        }
        return KEEL_OK;

    case CANSIMPLE_CMD_SET_INPUT_TORQUE:
        if (len < 4u)
        {
            return KEEL_ERR_INVALID_ARG;
        }
        out_rx->f32_a = unpack_f32_le(&data[0]);
        return KEEL_OK;

    case CANSIMPLE_CMD_SET_LIMITS:
        if (len < 8u)
        {
            return KEEL_ERR_INVALID_ARG;
        }
        out_rx->f32_a = unpack_f32_le(&data[0]);
        out_rx->f32_b = unpack_f32_le(&data[4]);
        return KEEL_OK;

    case CANSIMPLE_CMD_GET_ENCODER_ESTIMATES:
    case CANSIMPLE_CMD_GET_ENCODER_COUNT:
    case CANSIMPLE_CMD_GET_IQ:
    case CANSIMPLE_CMD_GET_BUS_VOLT_CURR:
    case CANSIMPLE_CMD_GET_TORQUES:
        /* Allow zero-length CAN FD data frames as query requests (CAN FD has no RTR). */
        return KEEL_OK;

    default:
        return KEEL_ERR_NOT_FOUND;
    }
}

keel_err_t cansimple_encode_heartbeat(const cansimple_heartbeat_t *hb,
                                      uint8_t out_data[CANSIMPLE_FRAME_LEN])
{
    if ((hb == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pack_u32_le(&out_data[0], hb->axis_error);
    out_data[4] = hb->axis_state;
    out_data[5] = hb->flags;
    out_data[6] = 0u;
    out_data[7] = 0u;
    return KEEL_OK;
}

keel_err_t cansimple_encode_encoder(const cansimple_encoder_t *enc,
                                    uint8_t out_data[CANSIMPLE_FRAME_LEN])
{
    if ((enc == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pack_f32_le(&out_data[0], enc->pos_turns);
    pack_f32_le(&out_data[4], enc->vel_turns_s);
    return KEEL_OK;
}

keel_err_t cansimple_encode_enc_count(const cansimple_enc_count_t *cnt,
                                      uint8_t out_data[CANSIMPLE_FRAME_LEN])
{
    if ((cnt == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pack_u32_le(&out_data[0], (uint32_t)cnt->shadow_count);
    pack_u32_le(&out_data[4], (uint32_t)cnt->count_in_cpr);
    return KEEL_OK;
}

keel_err_t cansimple_encode_iq(const cansimple_iq_t *iq,
                               uint8_t out_data[CANSIMPLE_FRAME_LEN])
{
    if ((iq == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pack_f32_le(&out_data[0], iq->iq_setpoint_a);
    pack_f32_le(&out_data[4], iq->iq_measured_a);
    return KEEL_OK;
}

keel_err_t cansimple_encode_bus_vi(const cansimple_bus_vi_t *vi,
                                   uint8_t out_data[CANSIMPLE_FRAME_LEN])
{
    if ((vi == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pack_f32_le(&out_data[0], vi->bus_voltage_v);
    pack_f32_le(&out_data[4], vi->bus_current_a);
    return KEEL_OK;
}

keel_err_t cansimple_encode_torques(const cansimple_torques_t *trq,
                                    uint8_t out_data[CANSIMPLE_FRAME_LEN])
{
    if ((trq == NULL) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    pack_f32_le(&out_data[0], trq->torque_target_nm);
    pack_f32_le(&out_data[4], trq->torque_estimate_nm);
    return KEEL_OK;
}
