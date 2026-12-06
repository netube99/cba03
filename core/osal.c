#include "core/osal.h"
#include "core/osal_port.h"
#include "core/assert.h"

#include <stddef.h>

typedef struct
{
    volatile uint32_t locked;
} baremetal_mutex_t;

typedef struct
{
    volatile uint32_t count;
    uint32_t max_count;
} baremetal_sem_t;

CORE_STATIC_ASSERT(sizeof(baremetal_mutex_t) <=
                       sizeof(((osal_mutex_t *)0)->storage),
                   "baremetal_mutex_t exceeds osal_mutex_t storage");
CORE_STATIC_ASSERT(sizeof(baremetal_sem_t) <=
                       sizeof(((osal_sem_t *)0)->storage),
                   "baremetal_sem_t exceeds osal_sem_t storage");

uint32_t osal_irq_save(void)
{
    return osal_port_irq_save();
}

void osal_irq_restore(uint32_t state)
{
    osal_port_irq_restore(state);
}

uint32_t osal_get_tick_ms(void)
{
    return osal_port_tick_ms();
}

void osal_delay_ms(uint32_t ms)
{
    osal_port_delay_ms(ms);
}

void osal_delay_until(uint32_t *last_wake_ms, uint32_t period_ms)
{
    uint32_t now = 0u;
    uint32_t elapsed = 0u;

    if ((last_wake_ms == NULL) || (period_ms == 0u))
    {
        return;
    }

    now = osal_port_tick_ms();
    elapsed = (uint32_t)(now - *last_wake_ms);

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

void osal_yield(void)
{
    osal_port_idle();
}

keel_err_t osal_mutex_init(osal_mutex_t *mtx)
{
    baremetal_mutex_t *bm = NULL;

    if (mtx == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    bm = (baremetal_mutex_t *)(void *)mtx->storage;
    bm->locked = 0u;
    mtx->handle = bm;
    return KEEL_OK;
}

keel_err_t osal_mutex_lock(osal_mutex_t *mtx, uint32_t timeout_ms)
{
    baremetal_mutex_t *bm = NULL;

    UNUSED(timeout_ms);

    if ((mtx == NULL) || (mtx->handle == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    bm = (baremetal_mutex_t *)mtx->handle;
    if (bm->locked != 0u)
    {
        return KEEL_ERR_TIMEOUT;
    }

    bm->locked = 1u;
    return KEEL_OK;
}

void osal_mutex_unlock(osal_mutex_t *mtx)
{
    baremetal_mutex_t *bm = NULL;

    CORE_ASSERT((mtx != NULL) && (mtx->handle != NULL));
    bm = (baremetal_mutex_t *)mtx->handle;
    CORE_ASSERT(bm->locked != 0u);
    bm->locked = 0u;
}

keel_err_t osal_sem_init(osal_sem_t *sem, uint32_t initial_count,
                         uint32_t max_count)
{
    baremetal_sem_t *bs = NULL;

    if ((sem == NULL) || (max_count == 0u) || (initial_count > max_count))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    bs = (baremetal_sem_t *)(void *)sem->storage;
    bs->count = initial_count;
    bs->max_count = max_count;
    sem->handle = bs;
    return KEEL_OK;
}

keel_err_t osal_sem_take(osal_sem_t *sem, uint32_t timeout_ms)
{
    baremetal_sem_t *bs = NULL;
    uint32_t start_ms = 0u;

    if ((sem == NULL) || (sem->handle == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    bs = (baremetal_sem_t *)sem->handle;
    start_ms = osal_port_tick_ms();

    for (;;)
    {
        uint32_t irq_state = osal_irq_save();
        if (bs->count > 0u)
        {
            bs->count--;
            osal_irq_restore(irq_state);
            return KEEL_OK;
        }

        if ((timeout_ms == 0u) ||
            ((timeout_ms != OSAL_WAIT_FOREVER) &&
             ((uint32_t)(osal_port_tick_ms() - start_ms) >= timeout_ms)))
        {
            osal_irq_restore(irq_state);
            return KEEL_ERR_TIMEOUT;
        }

        /* Sleep while IRQ-masked to eliminate lost-wakeup race */
        osal_port_wfi_from_irq_disabled(irq_state);
    }
}

keel_err_t osal_sem_give(osal_sem_t *sem)
{
    baremetal_sem_t *bs = NULL;
    uint32_t irq_state = 0u;

    if ((sem == NULL) || (sem->handle == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    bs = (baremetal_sem_t *)sem->handle;
    irq_state = osal_irq_save();
    if (bs->count >= bs->max_count)
    {
        osal_irq_restore(irq_state);
        return KEEL_ERR_NO_MEM;
    }
    bs->count++;
    osal_irq_restore(irq_state);
    return KEEL_OK;
}

keel_err_t osal_sem_give_from_isr(osal_sem_t *sem)
{
    return osal_sem_give(sem);
}
