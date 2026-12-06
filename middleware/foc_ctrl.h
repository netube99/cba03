#ifndef MIDDLEWARE_FOC_CTRL_H
#define MIDDLEWARE_FOC_CTRL_H

#include <stdbool.h>
#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef enum
{
    FOC_MODE_IDLE = 0,
    FOC_MODE_ALIGN = 1,
    FOC_MODE_OPENLOOP = 2,
    FOC_MODE_CURRENT = 3,
    FOC_MODE_VELOCITY = 4,
    FOC_MODE_POSITION = 5,
} foc_mode_t;

#define FOC_FAULT_NONE 0u
#define FOC_FAULT_OVERVOLTAGE (1u << 0u)
#define FOC_FAULT_UNDERVOLTAGE (1u << 1u)
#define FOC_FAULT_OVERCURRENT (1u << 2u)
#define FOC_FAULT_NOT_CALIBRATED (1u << 3u)

typedef struct
{
    float kp;
    float ki;
    float integral;
    float out_min;
    float out_max;
} foc_pi_t;

typedef struct
{
    uint8_t pole_pairs;
    int8_t enc_dir;
    float zero_offset_rad;

    float kp_id;
    float ki_id;
    float kp_iq;
    float ki_iq;

    float kp_vel;
    float ki_vel;
    float kp_pos;

    float i_limit_a;
    float i_fault_a;
    float v_bus_min;
    float v_bus_max;
    float v_mod_ratio;
    float min_duty;
    float max_duty;
    float max_sample_duty;
    float vel_limit_rad_s;
    float align_voltage_v;

    float dt_fast_s;
    uint16_t outer_div;
} foc_params_t;

typedef struct
{
    float ia_raw;
    float ib_raw;
    float ic_raw;
    float v_bus;
    float single_turn_rad;
    float mech_pos_rad;
    float mech_vel_rad_s;
} foc_meas_t;

typedef struct
{
    bool pwm_enable;
    float da;
    float db;
    float dc;
} foc_out_t;

typedef struct
{
    foc_params_t params;
    foc_mode_t mode;
    uint32_t fault_mask;
    bool calibrated;

    foc_pi_t pi_id;
    foc_pi_t pi_iq;
    foc_pi_t pi_vel;

    float target_iq;
    float target_vel;
    float target_pos;
    float openloop_vd;
    float openloop_vq;
    float openloop_omega_e;
    float openloop_theta_e;

    /* Last computed state for telemetry & KCL reconstruction. */
    float prev_da;
    float prev_db;
    float prev_dc;
    float ia;
    float ib;
    float ic;
    float id;
    float iq;
    float vd;
    float vq;
    float iq_ref;
    float vel_ref;
    float elec_angle_rad;

    /* Internal counters. */
    uint16_t outer_cnt;
    uint32_t align_ticks;
    float align_mech_start;
} foc_ctrl_t;

/**
 * @brief Populate conservative CBA03 default parameters (< 10% power/speed safe limits).
 */
void foc_params_default_cba03(foc_params_t *params);

/**
 * @brief Initialize PI controller state.
 */
void foc_pi_init(foc_pi_t *pi, float kp, float ki, float out_min,
                 float out_max);

/**
 * @brief Reset PI integrator to zero.
 */
void foc_pi_reset(foc_pi_t *pi);

/**
 * @brief Run one PI step with clamping anti-windup.
 */
float foc_pi_step(foc_pi_t *pi, float error, float dt_s);

/**
 * @brief Initialize FOC controller with given parameters.
 */
CORE_NODISCARD keel_err_t foc_ctrl_init(foc_ctrl_t *ctrl,
                                        const foc_params_t *params);

/**
 * @brief Clear latched fault flags (keeps mode IDLE).
 */
void foc_ctrl_clear_faults(foc_ctrl_t *ctrl);

/**
 * @brief Request a new operating mode and primary/secondary command setpoints.
 */
CORE_NODISCARD keel_err_t foc_ctrl_set_mode(foc_ctrl_t *ctrl, foc_mode_t mode,
                                            float param0, float param1);

/**
 * @brief Execute one 40 kHz fast-loop FOC step.
 */
void foc_ctrl_step(foc_ctrl_t *ctrl, const foc_meas_t *meas, foc_out_t *out);

#ifdef __cplusplus
}
#endif

#endif /* MIDDLEWARE_FOC_CTRL_H */
