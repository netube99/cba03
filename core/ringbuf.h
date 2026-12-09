#ifndef CORE_RINGBUF_H
#define CORE_RINGBUF_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
#include <atomic>
#else
#include <stdatomic.h>
#endif

#include "core/err.h"
#include "core/types.h"

#ifdef __cplusplus
extern "C"
{
#endif

#ifdef __cplusplus
typedef std::atomic<size_t> ringbuf_atomic_size_t;
#else
typedef _Atomic size_t ringbuf_atomic_size_t;
#endif

/**
 * @brief Lock-free single-producer / single-consumer (SPSC) byte ring buffer.
 * @note  Capacity must be a power of two (at least 2 bytes).
 * @note  Safe across ISR/task and SMP/AMP cores via acquire/release atomics
 *        (uses load/store only; zero RMW atomics for Cortex-M0/M0+ link safety).
 */
typedef struct
{
    uint8_t *buf;
    size_t mask;
    ringbuf_atomic_size_t head;
    ringbuf_atomic_size_t tail;
} ringbuf_t;

/**
 * @brief Initialize a ring buffer over a caller-owned power-of-two array.
 */
CORE_NODISCARD keel_err_t ringbuf_init(ringbuf_t *rb, uint8_t *buf, size_t size);

/**
 * @brief Reset read and write indices to empty.
 * @note  Not ISR-safe while a producer or consumer ISR is active.
 */
void ringbuf_clear(ringbuf_t *rb);

/**
 * @brief Return the number of bytes currently available to read.
 * @note  Exact conservative lower bound when called by the consumer.
 *        When called by a third-party observer, returns a non-underflowing
 *        bounded snapshot in [0, capacity] (may overestimate under heavy preemption).
 */
size_t ringbuf_avail(const ringbuf_t *rb);

/**
 * @brief Return the number of free bytes available to write.
 * @note  Exact conservative lower bound when called by the producer.
 *        When called by a third-party observer, returns a non-underflowing
 *        bounded snapshot in [0, capacity] (may underestimate under heavy preemption).
 */
size_t ringbuf_free(const ringbuf_t *rb);

/**
 * @brief Push a single byte into the ring buffer.
 * @return KEEL_OK on success, KEEL_ERR_NO_MEM if full, KEEL_ERR_INVALID_ARG on bad arg.
 */
CORE_NODISCARD keel_err_t ringbuf_push(ringbuf_t *rb, uint8_t byte);

/**
 * @brief Pop a single byte from the ring buffer.
 * @return KEEL_OK on success, KEEL_ERR_EMPTY if empty, KEEL_ERR_INVALID_ARG on bad arg.
 */
CORE_NODISCARD keel_err_t ringbuf_pop(ringbuf_t *rb, uint8_t *out_byte);

/**
 * @brief Write up to @p len bytes into the ring buffer (2-segment memcpy).
 * @return Number of bytes actually written.
 */
size_t ringbuf_write(ringbuf_t *rb, const uint8_t *data, size_t len);

/**
 * @brief Read up to @p len bytes from the ring buffer (2-segment memcpy).
 * @return Number of bytes actually read.
 */
size_t ringbuf_read(ringbuf_t *rb, uint8_t *out_data, size_t len);

/**
 * @brief Obtain a contiguous writable memory span for zero-copy DMA RX.
 * @param rb      Initialized ring buffer.
 * @param out_ptr Receives pointer to the start of the writable linear span.
 * @return Number of contiguous writable bytes available (0 if full or invalid).
 */
size_t ringbuf_write_span(ringbuf_t *rb, uint8_t **out_ptr);

/**
 * @brief Publish @p len bytes previously written into @ref ringbuf_write_span.
 * @note  @p len must not exceed the value returned by @ref ringbuf_write_span.
 */
void ringbuf_write_commit(ringbuf_t *rb, size_t len);

/**
 * @brief Obtain a contiguous readable memory span for zero-copy DMA TX.
 * @param rb      Initialized ring buffer.
 * @param out_ptr Receives pointer to the start of the readable linear span.
 * @return Number of contiguous readable bytes available (0 if empty or invalid).
 */
size_t ringbuf_read_span(const ringbuf_t *rb, const uint8_t **out_ptr);

/**
 * @brief Release @p len bytes previously consumed from @ref ringbuf_read_span.
 * @note  @p len must not exceed the value returned by @ref ringbuf_read_span.
 */
void ringbuf_read_consume(ringbuf_t *rb, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* CORE_RINGBUF_H */
