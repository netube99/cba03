#ifndef TARGETS_APP_APP_COMMON_H
#define TARGETS_APP_APP_COMMON_H

#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define APP_TAG "app"

/**
 * @brief Execute shared Stages 1-3 boot sequence, diagnostic metadata print,
 *        previous fault dump, image confirmation, and panic-safe assertion setup.
 */
CORE_NODISCARD keel_err_t app_boot_stages_1_to_3(void);

#ifdef __cplusplus
}
#endif

#endif /* TARGETS_APP_APP_COMMON_H */
