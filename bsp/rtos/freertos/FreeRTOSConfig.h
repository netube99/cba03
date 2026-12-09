#ifndef BSP_RTOS_FREERTOS_CONFIG_H
#define BSP_RTOS_FREERTOS_CONFIG_H

#include <stdint.h>

#include "core/assert.h"
#include "core/err.h"
#include "core/types.h"

CORE_NORETURN void bsp_fatal(keel_err_t err);
uint32_t bsp_cpu_clock_hz(void);

#if defined(__has_include)
#if __has_include("freertos_port_cfg.h")
#include "freertos_port_cfg.h"
#endif
#endif

/* clang-format off */
/* Reason: FreeRTOS kernel configuration macros */
#define configUSE_PREEMPTION                    1
#define configUSE_PORT_OPTIMISED_TASK_SELECTION 0
#define configUSE_IDLE_HOOK                     0
#define configUSE_TICK_HOOK                     0
#define configTICK_RATE_HZ                      ((TickType_t)1000)
#ifndef configMAX_PRIORITIES
#define configMAX_PRIORITIES                    6
#endif
#define configMAX_TASK_NAME_LEN                 16
#define configTICK_TYPE_WIDTH_IN_BITS           TICK_TYPE_WIDTH_32_BITS
#define configIDLE_SHOULD_YIELD                 1
#define configUSE_MUTEXES                       1
#define configUSE_RECURSIVE_MUTEXES             0
#define configUSE_COUNTING_SEMAPHORES           1
#define configQUEUE_REGISTRY_SIZE               0

/* Compile-time static allocation only (zero dynamic heap) */
#define configSUPPORT_STATIC_ALLOCATION         1
#define configSUPPORT_DYNAMIC_ALLOCATION        0

#define configUSE_CO_ROUTINES                   0
#ifndef configUSE_TIMERS
#define configUSE_TIMERS                        0
#endif

#define INCLUDE_vTaskPrioritySet                0
#define INCLUDE_uxTaskPriorityGet               0
#define INCLUDE_vTaskDelete                     1
#define INCLUDE_vTaskSuspend                    1
#define INCLUDE_vTaskDelayUntil                 1
#define INCLUDE_vTaskDelay                      1
#define INCLUDE_xTaskGetSchedulerState          1

#if defined(KEEL_FREERTOS_PORT_POSIX)
#define configCPU_CLOCK_HZ                      ((unsigned long)1000000)
#ifndef configMINIMAL_STACK_SIZE
#define configMINIMAL_STACK_SIZE                ((unsigned short)128)
#endif
#define configCHECK_FOR_STACK_OVERFLOW          0
#elif defined(KEEL_FREERTOS_PORT_ARM_CM0) || defined(KEEL_FREERTOS_PORT_ARM_CM3) || \
      defined(KEEL_FREERTOS_PORT_ARM_CM4F) || defined(KEEL_FREERTOS_PORT_ARM_CM7) || \
      defined(KEEL_FREERTOS_PORT_ARM_CM33_NTZ)
#define KEEL_FREERTOS_PORT_CORTEX_M             1
#define configCPU_CLOCK_HZ                      ((unsigned long)bsp_cpu_clock_hz())
#ifndef configMINIMAL_STACK_SIZE
#define configMINIMAL_STACK_SIZE                ((unsigned short)128)
#endif
#define configCHECK_FOR_STACK_OVERFLOW          2

#if defined(KEEL_FREERTOS_PORT_ARM_CM0) || defined(KEEL_FREERTOS_PORT_ARM_CM33_NTZ)
#define KEEL_FREERTOS_SYSTICK_IS_CMSIS          1
#ifndef configENABLE_MPU
#define configENABLE_MPU                        0
#endif
#ifndef configENABLE_FPU
#define configENABLE_FPU                        0
#endif
#ifndef configENABLE_TRUSTZONE
#define configENABLE_TRUSTZONE                  0
#endif
#define vPortSVCHandler                         SVC_Handler
#define xPortPendSVHandler                      PendSV_Handler
#define SysTick_Handler                         freertos_systick_handler
#else
#define vPortSVCHandler                         SVC_Handler
#define xPortPendSVHandler                      PendSV_Handler
#endif

#if defined(KEEL_FREERTOS_PORT_ARM_CM3) || defined(KEEL_FREERTOS_PORT_ARM_CM4F) || \
    defined(KEEL_FREERTOS_PORT_ARM_CM7) || defined(KEEL_FREERTOS_PORT_ARM_CM33_NTZ)
#ifndef configPRIO_BITS
#define configPRIO_BITS                         4
#endif
#ifndef configLIBRARY_LOWEST_INTERRUPT_PRIORITY
#define configLIBRARY_LOWEST_INTERRUPT_PRIORITY         ((1u << configPRIO_BITS) - 1u)
#endif
#ifndef configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY
#define configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY    5
#endif
#define configKERNEL_INTERRUPT_PRIORITY         (configLIBRARY_LOWEST_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#define configMAX_SYSCALL_INTERRUPT_PRIORITY    (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY << (8 - configPRIO_BITS))
#endif
#elif defined(KEEL_FREERTOS_PORT_RISCV) || defined(KEEL_FREERTOS_PORT_CUSTOM)
#ifndef configCPU_CLOCK_HZ
#define configCPU_CLOCK_HZ                      ((unsigned long)bsp_cpu_clock_hz())
#endif
#ifndef configMINIMAL_STACK_SIZE
#define configMINIMAL_STACK_SIZE                ((unsigned short)256)
#endif
#ifndef configCHECK_FOR_STACK_OVERFLOW
#define configCHECK_FOR_STACK_OVERFLOW          2
#endif
#else
#error "Unknown FreeRTOS port"
#endif

#if (configUSE_TIMERS == 1)
#ifndef configTIMER_TASK_PRIORITY
#define configTIMER_TASK_PRIORITY               (configMAX_PRIORITIES - 1)
#endif
#ifndef configTIMER_QUEUE_LENGTH
#define configTIMER_QUEUE_LENGTH                8
#endif
#ifndef configTIMER_TASK_STACK_DEPTH
#define configTIMER_TASK_STACK_DEPTH            (configMINIMAL_STACK_SIZE * 2)
#endif
#endif

#define configASSERT(x)                                                  \
    do                                                                   \
    {                                                                    \
        if ((x) == 0)                                                    \
        {                                                                \
            core_assert_fail(__FILE__, (uint32_t)__LINE__, "configASSERT"); \
        }                                                                \
    } while (0)
/* clang-format on */

#endif /* BSP_RTOS_FREERTOS_CONFIG_H */
