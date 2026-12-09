#include "bsp/bsp.h"
#include "core/log.h"
#include "core/osal.h"
#include "core/types.h"

#include <stdio.h>

static void host_log_stdout_sink(const char *data, size_t len, const void *ctx)
{
    UNUSED(ctx);
    if ((data != NULL) && (len > 0u))
    {
        (void)fwrite(data, 1u, len, stdout);
        (void)fflush(stdout);
    }
}

keel_err_t bsp_stage2_diag_init(void)
{
    log_init(host_log_stdout_sink, NULL, osal_get_tick_ms);
    log_set_level(LOG_LEVEL_INFO);
    return KEEL_OK;
}
