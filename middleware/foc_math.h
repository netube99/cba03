#ifndef MIDDLEWARE_FOC_MATH_H
#define MIDDLEWARE_FOC_MATH_H

#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define FOC_PI 3.14159265358979323846f
#define FOC_TWO_PI 6.28318530717958647692f
#define FOC_HALF_PI 1.57079632679489661923f
#define FOC_SQRT3 1.73205080756887729353f
#define FOC_INV_SQRT3 0.57735026918962576451f
#define FOC_SQRT3_OVER_2 0.86602540378443864676f
#define FOC_ONE_THIRD 0.33333333333333333333f

/**
 * @brief Clamp a float value to [lo, hi].
 */
float foc_clampf(float val, float lo, float hi);

/**
 * @brief Wrap angle in radians to [0, 2*pi).
 */
float foc_wrap_2pi(float angle_rad);

/**
 * @brief Wrap angle in radians to [-pi, pi).
 */
float foc_wrap_pi(float angle_rad);

/**
 * @brief Fast single-precision sine and cosine using 256-entry LUT + linear interpolation.
 * @note  Max absolute error < 1.5e-4 across all angles; zero libm calls.
 */
void foc_sincos(float angle_rad, float *out_sin, float *out_cos);

/**
 * @brief Amplitude-invariant 3-phase Clarke transform (a, b, c -> alpha, beta).
 */
void foc_clarke(float ia, float ib, float ic, float *out_alpha,
                float *out_beta);

/**
 * @brief Park transform (alpha, beta -> d, q).
 */
void foc_park(float alpha, float beta, float sin_t, float cos_t, float *out_d,
              float *out_q);

/**
 * @brief Inverse Park transform (d, q -> alpha, beta).
 */
void foc_inv_park(float vd, float vq, float sin_t, float cos_t,
                  float *out_alpha, float *out_beta);

/**
 * @brief Space-Vector PWM via min-max zero-sequence injection.
 * @param v_alpha   Alpha-axis voltage [V]
 * @param v_beta    Beta-axis voltage [V]
 * @param v_bus     DC bus voltage [V] (if < 1.0 V, outputs 0.5 neutral duty)
 * @param min_duty  Minimum allowed high-side duty [0..0.5]
 * @param max_duty  Maximum allowed high-side duty [0.5..1.0]
 * @param out_da    Phase A high-side duty
 * @param out_db    Phase B high-side duty
 * @param out_dc    Phase C high-side duty
 */
void foc_svpwm(float v_alpha, float v_beta, float v_bus, float min_duty,
               float max_duty, float *out_da, float *out_db, float *out_dc);

/**
 * @brief Low-side shunt KCL current reconstruction for high high-side duty cycle.
 *
 * When a phase's high-side duty exceeds max_sample_duty (meaning its low-side
 * conduction window is too narrow for reliable shunt sampling), reconstruct
 * that phase from the other two via ia + ib + ic = 0.
 */
void foc_reconstruct_currents(float ia_raw, float ib_raw, float ic_raw,
                              float da, float db, float dc,
                              float max_sample_duty, float *out_ia,
                              float *out_ib, float *out_ic);

#ifdef __cplusplus
}
#endif

#endif /* MIDDLEWARE_FOC_MATH_H */
