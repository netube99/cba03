#include "at32l021_ertc.h"
#include "mcu_port.h"

bool at32l021_backup_token_read(boot_token_t *out_tok)
{
    uint32_t raw = 0u;
    uint32_t raw_inv = 0u;

    crm_periph_clock_enable(CRM_PWC_PERIPH_CLOCK, TRUE);
    raw = ERTC->dt1;
    raw_inv = ERTC->dt2;
    return boot_token_decode(raw, raw_inv, out_tok);
}

void at32l021_backup_token_write(const boot_token_t *tok)
{
    uint32_t raw = boot_token_encode(tok);

    crm_periph_clock_enable(CRM_PWC_PERIPH_CLOCK, TRUE);
    pwc_battery_powered_domain_access(TRUE);
    ERTC->dt1 = raw;
    ERTC->dt2 = ~raw;
    pwc_battery_powered_domain_access(FALSE);
}

void at32l021_backup_token_clear(void)
{
    crm_periph_clock_enable(CRM_PWC_PERIPH_CLOCK, TRUE);
    pwc_battery_powered_domain_access(TRUE);
    ERTC->dt1 = 0u;
    ERTC->dt2 = 0u;
    pwc_battery_powered_domain_access(FALSE);
}
