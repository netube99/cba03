#ifndef BSP_MCU_COMMON_SEGGER_RTT_SINK_H
#define BSP_MCU_COMMON_SEGGER_RTT_SINK_H

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Initialize SEGGER RTT control block and channel 0 buffers.
 */
void bsp_rtt_init(void);

/**
 * @brief core/log.h write sink backed by SEGGER RTT channel 0 (non-blocking).
 */
void bsp_rtt_log_sink(const char *data, size_t len, const void *ctx);

#ifdef __cplusplus
}
#endif

#endif /* BSP_MCU_COMMON_SEGGER_RTT_SINK_H */
