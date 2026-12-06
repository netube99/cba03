#ifndef CORE_OSAL_H
#define CORE_OSAL_H

#include <stddef.h>
#include <stdint.h>
#include "core/err.h"
#include "core/types.h"
#include "keel_osal_cfg.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define OSAL_WAIT_FOREVER UINT32_MAX

typedef struct
{
    osal_storage_word_t storage[OSAL_MUTEX_STORAGE_WORDS];
    void *handle;
} osal_mutex_t;

typedef struct
{
    osal_storage_word_t storage[OSAL_SEM_STORAGE_WORDS];
    void *handle;
} osal_sem_t;

/**
 * @brief Enter a short, non-blocking critical section and return prior mask state.
 * @note  Concurrency: Nestable when paired with @ref osal_irq_restore.
 * @note  ISR safety: ISR-safe on baremetal & RTOS ports.
 * @note  CONTRACT: NEVER call any OS/RTOS API (osal_mutex_*, osal_sem_*,
 *        osal_delay_*, or FreeRTOS APIs) while inside an osal_irq_save section.
 */
uint32_t osal_irq_save(void);

/**
 * @brief Restore the interrupt/lock state previously returned by @ref osal_irq_save.
 * @note  ISR safety: ISR-safe.
 */
void osal_irq_restore(uint32_t state);

/**
 * @brief Return monotonic system uptime in milliseconds.
 * @note  Concurrency: Reentrant.
 * @note  ISR safety: ISR-safe.
 */
uint32_t osal_get_tick_ms(void);

/**
 * @brief Sleep or delay the current execution context for at least @p ms milliseconds.
 * @note  Concurrency: Reentrant.
 * @note  ISR safety: NOT ISR-safe.
 */
void osal_delay_ms(uint32_t ms);

/**
 * @brief Delay until @p *last_wake_ms + @p period_ms for drift-free periodic loops.
 * @param last_wake_ms Pointer to the previous wake timestamp (updated on return).
 * @param period_ms    Desired period in milliseconds.
 * @note  ISR safety: NOT ISR-safe.
 */
void osal_delay_until(uint32_t *last_wake_ms, uint32_t period_ms);

/**
 * @brief Yield CPU / run idle hook (no-op or WFI on baremetal, taskYIELD on RTOS).
 * @note  ISR safety: NOT ISR-safe.
 */
void osal_yield(void);

/**
 * @brief Initialize a statically allocated mutex.
 */
CORE_NODISCARD keel_err_t osal_mutex_init(osal_mutex_t *mtx);

/**
 * @brief Acquire a mutex with bounded timeout (or OSAL_WAIT_FOREVER).
 */
CORE_NODISCARD keel_err_t osal_mutex_lock(osal_mutex_t *mtx,
                                          uint32_t timeout_ms);

/**
 * @brief Release a previously acquired mutex.
 * @note  Triggers CORE_ASSERT on invalid handle or double/non-owner unlock.
 */
void osal_mutex_unlock(osal_mutex_t *mtx);

/**
 * @brief Initialize a statically allocated counting/binary semaphore.
 */
CORE_NODISCARD keel_err_t osal_sem_init(osal_sem_t *sem, uint32_t initial_count,
                                        uint32_t max_count);

/**
 * @brief Acquire (decrement) a semaphore with bounded timeout.
 */
CORE_NODISCARD keel_err_t osal_sem_take(osal_sem_t *sem, uint32_t timeout_ms);

/**
 * @brief Release (increment) a semaphore from task context.
 */
CORE_NODISCARD keel_err_t osal_sem_give(osal_sem_t *sem);

/**
 * @brief Release (increment) a semaphore from ISR context (non-blocking).
 */
CORE_NODISCARD keel_err_t osal_sem_give_from_isr(osal_sem_t *sem);

#ifdef __cplusplus
}
#endif

#endif /* CORE_OSAL_H */
