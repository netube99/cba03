#ifndef BSP_BOARDS_CBA03_REVS_REV_1_0_H
#define BSP_BOARDS_CBA03_REVS_REV_1_0_H

/* CBA03 (CBL89) hardware constants verified against CBA03_硬件倒推参考手册.md. */
#define BOARD_NAME_STR "cba03"
#define BOARD_PWM_FREQ_HZ 40000u
#define BOARD_PWM_ARR 3000u
#define BOARD_PWM_DEADTIME_TICKS 20u /* 83.3 ns @ 240 MHz */

/* Current sensing: 5 mOhm shunt, PGA diff gain 12, 3.3 V / 4096. */
#define BOARD_I_SCALE_A_PER_COUNT 0.013427734375f

/* VBUS divider: (90.9k + 3.01k) / 3.01k = 31.1993355, 3.3 V / 4096. */
#define BOARD_VBUS_SCALE_V_PER_COUNT 0.02513618342504f

#endif /* BSP_BOARDS_CBA03_REVS_REV_1_0_H */
