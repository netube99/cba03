#ifndef DRIVERS_KTH7823_H
#define DRIVERS_KTH7823_H

#include <stdbool.h>
#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define DRV_KTH7823_CPR 65536.0f
#define DRV_KTH7823_HALF_CPR 32768

/**
 * @brief Self-contained SPI read operation injected by BSP for KTH7823.
 */
typedef struct
{
    /** Optional hardware initialization callback (may be NULL). */
    keel_err_t (*init)(void *ctx);
    /** Read 16-bit raw angle count (SPI Mode 3, command 0x0000). */
    keel_err_t (*read_raw)(void *ctx, uint16_t *out_raw);
} drv_kth7823_ops_t;

/**
 * @brief Passive KTH7823 16-bit magnetic encoder driver instance.
 */
typedef struct
{
    const drv_kth7823_ops_t *ops;
    void *ctx;
    uint16_t raw;
    uint16_t prev_raw;
    int32_t turns;
    bool initialized;
    float single_turn_rad;
    float mech_angle_rad;
    float velocity_rad_s;
    float vel_lpf_alpha;
} drv_kth7823_t;

/**
 * @brief Initialize KTH7823 instance state (and call ops->init if provided).
 * @param enc            Encoder instance
 * @param vel_lpf_alpha  First-order velocity LPF coefficient in (0, 1]
 */
CORE_NODISCARD keel_err_t drv_kth7823_init(drv_kth7823_t *enc,
                                           float vel_lpf_alpha);

/**
 * @brief Feed a freshly sampled 16-bit raw count (e.g. from SPI DMA in 40 kHz ISR).
 * @param enc   Encoder instance
 * @param raw   16-bit raw count [0..65535]
 * @param dt_s  Time elapsed since previous update [s]
 */
void drv_kth7823_update_raw(drv_kth7823_t *enc, uint16_t raw, float dt_s);

/**
 * @brief Poll the encoder via ops->read_raw and update angle/velocity state.
 */
CORE_NODISCARD keel_err_t drv_kth7823_poll(drv_kth7823_t *enc, float dt_s);

/**
 * @brief Compute electrical angle in [0, 2*pi) from current single-turn mechanical angle.
 * @param enc             Encoder instance
 * @param pole_pairs      Motor pole pairs (e.g. 14 for CBA03)
 * @param dir             Encoder electrical direction (+1 or -1)
 * @param zero_offset_rad Mechanical angle corresponding to electrical angle 0 [rad]
 */
float drv_kth7823_elec_angle(const drv_kth7823_t *enc, uint8_t pole_pairs,
                             int8_t dir, float zero_offset_rad);

/**
 * @brief Compute normalized Vernier phase delta = frac(s - f) in [0, 1).
 */
float drv_kth7823_vernier_delta(uint16_t raw_pri, uint16_t raw_sec,
                                bool sec_reversed);

/**
 * @brief Solve unambiguous rotor turn count in [-4, +4] from 30:27 Vernier encoders.
 */
CORE_NODISCARD keel_err_t drv_kth7823_vernier_turns(uint16_t raw_pri,
                                                    uint16_t raw_sec,
                                                    bool sec_reversed,
                                                    float zero_delta,
                                                    int32_t *out_turns);

#ifdef __cplusplus
}
#endif

#endif /* DRIVERS_KTH7823_H */
