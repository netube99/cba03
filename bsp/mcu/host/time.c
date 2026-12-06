#include "host_port.h"
#include "core/osal_port.h"

#include <errno.h>
#include <time.h>

static struct timespec g_start_ts;
static int g_time_inited = 0;
static bool g_fake_mode = false;
static uint32_t g_fake_ms = 0u;

static uint64_t timespec_to_ms(const struct timespec *ts)
{
    return (uint64_t)ts->tv_sec * 1000ull + (uint64_t)ts->tv_nsec / 1000000ull;
}

void host_time_set_fake_mode(bool enabled, uint32_t initial_ms)
{
    g_fake_mode = enabled;
    g_fake_ms = initial_ms;
}

void host_time_advance_ms(uint32_t delta_ms)
{
    g_fake_ms += delta_ms;
}

keel_err_t host_time_init(void)
{
    if (clock_gettime(CLOCK_MONOTONIC, &g_start_ts) != 0)
    {
        return KEEL_ERR_FAIL;
    }
    g_time_inited = 1;
    return KEEL_OK;
}

uint32_t osal_port_tick_ms(void)
{
    struct timespec now;

    if (g_fake_mode)
    {
        return g_fake_ms;
    }
    if (!g_time_inited)
    {
        return 0u;
    }
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
    {
        return 0u;
    }
    return (uint32_t)(timespec_to_ms(&now) - timespec_to_ms(&g_start_ts));
}

void osal_port_delay_ms(uint32_t ms)
{
    struct timespec req;

    if (g_fake_mode)
    {
        g_fake_ms += ms;
        return;
    }

    req.tv_sec = (time_t)(ms / 1000u);
    req.tv_nsec = (long)((ms % 1000u) * 1000000u);
    while ((nanosleep(&req, &req) == -1) && (errno == EINTR))
    {
        /* Resume remaining sleep if interrupted by signal */
    }
}
