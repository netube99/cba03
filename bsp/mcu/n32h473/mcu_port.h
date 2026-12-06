#ifndef BSP_MCU_N32H473_MCU_PORT_H
#define BSP_MCU_N32H473_MCU_PORT_H

#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

CORE_NODISCARD keel_err_t n32h473_clock_init_240mhz(void);
const char *n32h473_clock_desc(void);
uint32_t bsp_cpu_clock_hz(void);

CORE_NODISCARD keel_err_t n32h473_timebase_init(void);

CORE_NODISCARD keel_err_t n32h473_uart3_init(uint32_t baudrate);
void n32h473_uart3_write(const char *data, size_t len);
void n32h473_uart3_emergency_write(const char *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BSP_MCU_N32H473_MCU_PORT_H */
