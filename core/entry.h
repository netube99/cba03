#ifndef CORE_ENTRY_H
#define CORE_ENTRY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Target-neutral firmware entry point invoked by board main().
 * @param max_cycles Optional cycle cap for host simulation (0 = run forever).
 * @return 0 on clean exit, negative @ref keel_err_t on fatal error.
 */
int keel_target_run(uint32_t max_cycles);

#ifdef __cplusplus
}
#endif

#endif /* CORE_ENTRY_H */
