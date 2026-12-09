#ifndef AT32L021_CONF_H
#define AT32L021_CONF_H

#ifdef __cplusplus
extern "C"
{
#endif

#if !defined(HEXT_VALUE)
#define HEXT_VALUE ((uint32_t)8000000)
#endif

#define HEXT_STARTUP_TIMEOUT ((uint16_t)0x3000)
#define HICK_VALUE ((uint32_t)8000000)
#define LEXT_VALUE ((uint32_t)32768)

#define CRM_MODULE_ENABLED
#define GPIO_MODULE_ENABLED
#define USART_MODULE_ENABLED
#define PWC_MODULE_ENABLED
#define FLASH_MODULE_ENABLED
#define MISC_MODULE_ENABLED
#define WDT_MODULE_ENABLED

#include "at32l021_crm.h"
#include "at32l021_gpio.h"
#include "at32l021_usart.h"
#include "at32l021_pwc.h"
#include "at32l021_flash.h"
#include "at32l021_misc.h"
#include "at32l021_wdt.h"

#ifdef __cplusplus
}
#endif

#endif /* AT32L021_CONF_H */
