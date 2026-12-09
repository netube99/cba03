#include "bsp/bsp.h"
#include "core/entry.h"

int main(void)
{
    keel_err_t err = (keel_err_t)keel_target_run(0u);
    bsp_fatal(err);
}
