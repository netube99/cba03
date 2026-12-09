#include "core/osal.h"
#include "core/osal_port.h"
#include "bsp/bsp.h"
#include "core/assert.h"
#include "core/types.h"

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"
#if (configUSE_TIMERS == 1)
#include "timers.h"
#endif

#include <stddef.h>

CORE_STATIC_ASSERT(sizeof(StaticSemaphore_t) <= sizeof(((osal_mutex_t *)0)->storage),
                   "StaticSemaphore_t exceeds osal_mutex_t storage");
CORE_STATIC_ASSERT(sizeof(StaticSemaphore_t) <= sizeof(((osal_sem_t *)0)->storage),
                   "StaticSemaphore_t exceeds osal_sem_t storage");
CORE_STATIC_ASSERT(configTICK_RATE_HZ == 1000, "osal_freertos requires configTICK_RATE_HZ == 1000");

#ifdef KEEL_FREERTOS_PORT_CORTEX_M
#ifdef KEEL_FREERTOS_SYSTICK_IS_CMSIS
extern void SysTick_Handler(void); /* NOLINT(readability-identifier-naming) */
#else
extern void xPortSysTickHandler(void); /* NOLINT(readability-identifier-naming) */
#endif
void osal_freertos_systick_hook(void);
#endif

static StaticTask_t g_idle_task_tcb;
static StackType_t g_idle_task_stack[configMINIMAL_STACK_SIZE];
#if (configUSE_TIMERS == 1)
static StaticTask_t g_timer_task_tcb;
static StackType_t g_timer_task_stack[configTIMER_TASK_STACK_DEPTH];
#endif
static volatile bool g_tick_offset_latched = false;
static volatile uint32_t g_tick_offset_ms = 0u;

static bool osal_is_inside_isr(void)
{
#if defined(KEEL_FREERTOS_PORT_CORTEX_M) || defined(xPortIsInsideInterrupt)
    return (xPortIsInsideInterrupt() == pdTRUE);
#elif defined(KEEL_FREERTOS_IS_INSIDE_ISR)
    return (KEEL_FREERTOS_IS_INSIDE_ISR() != 0);
#else
    return false;
#endif
}

static TickType_t osal_ms_to_ticks(uint32_t timeout_ms)
{
    if (timeout_ms == OSAL_WAIT_FOREVER)
    {
        return portMAX_DELAY;
    }
    return pdMS_TO_TICKS(timeout_ms);
}

uint32_t osal_irq_save(void)
{
#if defined(configNUMBER_OF_CORES) && (configNUMBER_OF_CORES > 1)
    return (uint32_t)taskENTER_CRITICAL_FROM_ISR();
#else
    return (uint32_t)portSET_INTERRUPT_MASK_FROM_ISR();
#endif
}

void osal_irq_restore(uint32_t state)
{
#if defined(configNUMBER_OF_CORES) && (configNUMBER_OF_CORES > 1)
    taskEXIT_CRITICAL_FROM_ISR((UBaseType_t)state);
#else
    portCLEAR_INTERRUPT_MASK_FROM_ISR(state);
#endif
}

uint32_t osal_get_tick_ms(void)
{
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        TickType_t rtos_ticks =
            osal_is_inside_isr() ? xTaskGetTickCountFromISR() : xTaskGetTickCount();
        if (!g_tick_offset_latched)
        {
            uint32_t irq_state = osal_irq_save();
            if (!g_tick_offset_latched)
            {
                uint32_t port_ms = osal_port_tick_ms();
                g_tick_offset_ms = (uint32_t)(port_ms - (uint32_t)rtos_ticks);
                g_tick_offset_latched = true;
            }
            osal_irq_restore(irq_state);
        }
        return (uint32_t)(g_tick_offset_ms + (uint32_t)rtos_ticks);
    }
    return osal_port_tick_ms();
}

void osal_delay_ms(uint32_t ms)
{
    if (ms == 0u)
    {
        return;
    }

    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        vTaskDelay(pdMS_TO_TICKS(ms));
        return;
    }

    osal_port_delay_ms(ms);
}

void osal_delay_until(uint32_t *last_wake_ms, uint32_t period_ms)
{
    if ((last_wake_ms == NULL) || (period_ms == 0u))
    {
        return;
    }

    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        TickType_t wake = 0u;

        (void)osal_get_tick_ms();
        wake = (TickType_t)(*last_wake_ms - g_tick_offset_ms);
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(period_ms));
        *last_wake_ms = (uint32_t)(g_tick_offset_ms + (uint32_t)wake);
        return;
    }

    {
        uint32_t now = osal_port_tick_ms();
        uint32_t elapsed = (uint32_t)(now - *last_wake_ms);
        if (elapsed < period_ms)
        {
            osal_port_delay_ms(period_ms - elapsed);
            *last_wake_ms += period_ms;
        }
        else
        {
            *last_wake_ms = now;
        }
    }
}

void osal_yield(void)
{
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        taskYIELD();
        return;
    }

    osal_port_idle();
}

keel_err_t osal_mutex_init(osal_mutex_t *mtx)
{
    SemaphoreHandle_t handle = NULL;

    if (mtx == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    handle = xSemaphoreCreateMutexStatic((StaticSemaphore_t *)(void *)mtx->storage);
    if (handle == NULL)
    {
        return KEEL_ERR_FAIL;
    }

    mtx->handle = handle;
    return KEEL_OK;
}

keel_err_t osal_mutex_lock(osal_mutex_t *mtx, uint32_t timeout_ms)
{
    TickType_t ticks = 0u;

    if ((mtx == NULL) || (mtx->handle == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        ticks = osal_ms_to_ticks(timeout_ms);
    }

    if (xSemaphoreTake((SemaphoreHandle_t)mtx->handle, ticks) != pdTRUE)
    {
        return KEEL_ERR_TIMEOUT;
    }

    return KEEL_OK;
}

void osal_mutex_unlock(osal_mutex_t *mtx)
{
    CORE_ASSERT((mtx != NULL) && (mtx->handle != NULL));
    CORE_ASSERT(xSemaphoreGive((SemaphoreHandle_t)mtx->handle) == pdTRUE);
}

keel_err_t osal_sem_init(osal_sem_t *sem, uint32_t initial_count, uint32_t max_count)
{
    SemaphoreHandle_t handle = NULL;

    if ((sem == NULL) || (max_count == 0u) || (initial_count > max_count))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    handle = xSemaphoreCreateCountingStatic((UBaseType_t)max_count, (UBaseType_t)initial_count,
                                            (StaticSemaphore_t *)(void *)sem->storage);
    if (handle == NULL)
    {
        return KEEL_ERR_FAIL;
    }

    sem->handle = handle;
    return KEEL_OK;
}

keel_err_t osal_sem_take(osal_sem_t *sem, uint32_t timeout_ms)
{
    TickType_t ticks = 0u;
    SemaphoreHandle_t handle = NULL;

    if ((sem == NULL) || (sem->handle == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    handle = (SemaphoreHandle_t)sem->handle;

    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        ticks = osal_ms_to_ticks(timeout_ms);
        if (xSemaphoreTake(handle, ticks) != pdTRUE)
        {
            return KEEL_ERR_TIMEOUT;
        }
        return KEEL_OK;
    }

    /* Pre-scheduler (Stage 1-3): poll + IRQ-masked WFI so DMA/IRQ init works */
    {
        uint32_t start_ms = osal_port_tick_ms();
        for (;;)
        {
            uint32_t irq_state = 0u;

            if (xSemaphoreTake(handle, 0u) == pdTRUE)
            {
                return KEEL_OK;
            }

            irq_state = osal_port_irq_save();
            if (uxSemaphoreGetCountFromISR(handle) > 0u)
            {
                osal_port_irq_restore(irq_state);
                continue;
            }

            if ((timeout_ms == 0u) || ((timeout_ms != OSAL_WAIT_FOREVER) &&
                                       ((uint32_t)(osal_port_tick_ms() - start_ms) >= timeout_ms)))
            {
                osal_port_irq_restore(irq_state);
                return KEEL_ERR_TIMEOUT;
            }

            osal_port_wfi_from_irq_disabled(irq_state);
        }
    }
}

keel_err_t osal_sem_give(osal_sem_t *sem)
{
    if ((sem == NULL) || (sem->handle == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (xSemaphoreGive((SemaphoreHandle_t)sem->handle) != pdTRUE)
    {
        return KEEL_ERR_NO_MEM;
    }

    return KEEL_OK;
}

keel_err_t osal_sem_give_from_isr(osal_sem_t *sem)
{
    BaseType_t woken = pdFALSE;

    if ((sem == NULL) || (sem->handle == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    if (xSemaphoreGiveFromISR((SemaphoreHandle_t)sem->handle, &woken) != pdTRUE)
    {
        return KEEL_ERR_NO_MEM;
    }

    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
        portYIELD_FROM_ISR(woken);
    }
    return KEEL_OK;
}

#ifdef KEEL_FREERTOS_PORT_CORTEX_M
void osal_freertos_systick_hook(void)
{
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED)
    {
#ifdef KEEL_FREERTOS_SYSTICK_IS_CMSIS
        SysTick_Handler();
#else
        xPortSysTickHandler();
#endif
    }
}
#endif

void vApplicationGetIdleTaskMemory(StaticTask_t **out_tcb_buf, StackType_t **out_stack_buf,
                                   configSTACK_DEPTH_TYPE *out_stack_size)
{
    *out_tcb_buf = &g_idle_task_tcb;
    *out_stack_buf = g_idle_task_stack;
    *out_stack_size = (configSTACK_DEPTH_TYPE)configMINIMAL_STACK_SIZE;
}

#if (configUSE_TIMERS == 1)
CORE_WEAK void vApplicationGetTimerTaskMemory(StaticTask_t **out_tcb_buf,
                                              StackType_t **out_stack_buf,
                                              configSTACK_DEPTH_TYPE *out_stack_size)
{
    *out_tcb_buf = &g_timer_task_tcb;
    *out_stack_buf = g_timer_task_stack;
    *out_stack_size = (configSTACK_DEPTH_TYPE)configTIMER_TASK_STACK_DEPTH;
}
#endif

#if (configCHECK_FOR_STACK_OVERFLOW > 0)
/* Reason: FreeRTOS prototype requires non-const char * */
void vApplicationStackOverflowHook(TaskHandle_t task,
                                   char *task_name) /* NOLINT(readability-non-const-parameter) */
{
    UNUSED(task);
    UNUSED(task_name);
    bsp_fatal(KEEL_ERR_NO_MEM);
}
#endif
