#include "segger_rtt_sink.h"

#include "SEGGER_RTT.h"
#include "core/types.h"

void bsp_rtt_init(void)
{
    SEGGER_RTT_Init();
}

void bsp_rtt_log_sink(const char *data, size_t len, const void *ctx)
{
    UNUSED(ctx);

    if ((data == NULL) || (len == 0u))
    {
        return;
    }

    (void)SEGGER_RTT_Write(0u, data, (unsigned)len);
}
