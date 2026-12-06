#include "app/app.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool parse_cycles(const char *arg, uint32_t *out_cycles)
{
    char *endptr = NULL;
    unsigned long val = 0ul;

    if ((arg == NULL) || (*arg == '\0') || (*arg == '-'))
    {
        return false;
    }

    errno = 0;
    val = strtoul(arg, &endptr, 10);
    if ((errno != 0) || (endptr == arg) || (*endptr != '\0') ||
        (val > (unsigned long)UINT32_MAX))
    {
        return false;
    }

    *out_cycles = (uint32_t)val;
    return true;
}

int main(int argc, char **argv)
{
    uint32_t cycles = 3u;

    for (int i = 1; i < argc; i++)
    {
        if (strncmp(argv[i], "--cycles=", 9) == 0)
        {
            if (!parse_cycles(&argv[i][9], &cycles))
            {
                (void)fprintf(stderr, "Invalid --cycles value: %s\n",
                              &argv[i][9]);
                return 1;
            }
        }
        else
        {
            (void)fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            return 1;
        }
    }

    return app_run(cycles);
}
