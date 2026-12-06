#ifndef APP_APP_H
#define APP_APP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Run the 4-stage firmware boot sequence and periodic application loop.
 * @param max_cycles Number of heartbeat cycles to execute (0 = run forever).
 * @return 0 on clean exit, negative @ref keel_err_t on initialization failure.
 */
int app_run(uint32_t max_cycles);

#ifdef __cplusplus
}
#endif

#endif /* APP_APP_H */
