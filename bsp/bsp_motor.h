#ifndef BSP_BSP_MOTOR_H
#define BSP_BSP_MOTOR_H

#include <stdbool.h>
#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct
{
    uint32_t id;
    uint8_t len;
    bool is_fd;
    bool brs;
    bool is_rtr;
    uint8_t data[8];
} bsp_can_frame_t;

typedef struct
{
    float ia_a;
    float ib_a;
    float ic_a;
    float v_bus;
    uint16_t enc_raw;
} bsp_motor_sample_t;

typedef struct
{
    bool pwm_enable;
    float da;
    float db;
    float dc;
} bsp_motor_cmd_t;

typedef void (*bsp_foc_isr_cb_t)(const bsp_motor_sample_t *sample, bsp_motor_cmd_t *out_cmd);

CORE_NODISCARD keel_err_t bsp_can_send(const bsp_can_frame_t *frame);
bool bsp_can_recv(bsp_can_frame_t *out_frame);
void bsp_can_poll_recovery(void);

CORE_NODISCARD keel_err_t bsp_motor_start(bsp_foc_isr_cb_t cb);
void bsp_motor_stop(void);
uint32_t bsp_motor_isr_count(void);
CORE_NODISCARD keel_err_t bsp_motor_read_sec_encoder(uint16_t *out_raw);

#ifdef __cplusplus
}
#endif

#endif /* BSP_BSP_MOTOR_H */
