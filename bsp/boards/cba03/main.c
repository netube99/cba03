#include "app/app.h"
#include "bsp/bsp.h"

int main(void)
{
    keel_err_t err = app_run(0u);
    bsp_fatal(err);
}
