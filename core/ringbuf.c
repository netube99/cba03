#include "core/ringbuf.h"
#include "core/assert.h"

#include <stdatomic.h>
#include <stddef.h>
#include <string.h>

static bool is_power_of_two(size_t val)
{
    return (val >= 2u) && ((val & (val - 1u)) == 0u);
}

keel_err_t ringbuf_init(ringbuf_t *rb, uint8_t *buf, size_t size)
{
    if ((rb == NULL) || (buf == NULL) || !is_power_of_two(size))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    rb->buf = buf;
    rb->mask = size - 1u;
    atomic_store_explicit(&rb->head, 0u, memory_order_relaxed);
    atomic_store_explicit(&rb->tail, 0u, memory_order_relaxed);
    return KEEL_OK;
}

void ringbuf_clear(ringbuf_t *rb)
{
    if (rb != NULL)
    {
        atomic_store_explicit(&rb->head, 0u, memory_order_relaxed);
        atomic_store_explicit(&rb->tail, 0u, memory_order_relaxed);
    }
}

size_t ringbuf_avail(const ringbuf_t *rb)
{
    size_t tail = 0u;
    size_t head = 0u;
    size_t cap = 0u;
    size_t diff = 0u;

    if ((rb == NULL) || (rb->buf == NULL))
    {
        return 0u;
    }

    /* Load tail before head so happens-before prevents unsigned underflow for observers */
    tail = atomic_load_explicit(&rb->tail, memory_order_acquire);
    head = atomic_load_explicit(&rb->head, memory_order_acquire);
    cap = rb->mask + 1u;
    diff = (size_t)(head - tail);
    return (diff > cap) ? cap : diff;
}

size_t ringbuf_free(const ringbuf_t *rb)
{
    if ((rb == NULL) || (rb->buf == NULL))
    {
        return 0u;
    }

    return (rb->mask + 1u) - ringbuf_avail(rb);
}

keel_err_t ringbuf_push(ringbuf_t *rb, uint8_t byte)
{
    size_t head = 0u;
    size_t tail = 0u;

    if ((rb == NULL) || (rb->buf == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    head = atomic_load_explicit(&rb->head, memory_order_relaxed);
    tail = atomic_load_explicit(&rb->tail, memory_order_acquire);
    if ((size_t)(head - tail) > rb->mask)
    {
        return KEEL_ERR_NO_MEM;
    }

    rb->buf[head & rb->mask] = byte;
    atomic_store_explicit(&rb->head, head + 1u, memory_order_release);
    return KEEL_OK;
}

keel_err_t ringbuf_pop(ringbuf_t *rb, uint8_t *out_byte)
{
    size_t head = 0u;
    size_t tail = 0u;

    if ((rb == NULL) || (rb->buf == NULL) || (out_byte == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    tail = atomic_load_explicit(&rb->tail, memory_order_relaxed);
    head = atomic_load_explicit(&rb->head, memory_order_acquire);
    if (head == tail)
    {
        return KEEL_ERR_EMPTY;
    }

    *out_byte = rb->buf[tail & rb->mask];
    atomic_store_explicit(&rb->tail, tail + 1u, memory_order_release);
    return KEEL_OK;
}

size_t ringbuf_write(ringbuf_t *rb, const uint8_t *data, size_t len)
{
    size_t head = 0u;
    size_t tail = 0u;
    size_t cap = 0u;
    size_t free_bytes = 0u;
    size_t to_write = 0u;
    size_t idx = 0u;
    size_t first = 0u;

    if ((rb == NULL) || (rb->buf == NULL) || (data == NULL) || (len == 0u))
    {
        return 0u;
    }

    cap = rb->mask + 1u;
    head = atomic_load_explicit(&rb->head, memory_order_relaxed);
    tail = atomic_load_explicit(&rb->tail, memory_order_acquire);
    free_bytes = cap - (size_t)(head - tail);
    to_write = (len < free_bytes) ? len : free_bytes;

    if (to_write == 0u)
    {
        return 0u;
    }

    idx = head & rb->mask;
    first = cap - idx;
    if (first > to_write)
    {
        first = to_write;
    }

    memcpy(&rb->buf[idx], data, first);
    if (to_write > first)
    {
        memcpy(&rb->buf[0], &data[first], to_write - first);
    }

    atomic_store_explicit(&rb->head, head + to_write, memory_order_release);
    return to_write;
}

size_t ringbuf_read(ringbuf_t *rb, uint8_t *out_data, size_t len)
{
    size_t head = 0u;
    size_t tail = 0u;
    size_t cap = 0u;
    size_t avail = 0u;
    size_t to_read = 0u;
    size_t idx = 0u;
    size_t first = 0u;

    if ((rb == NULL) || (rb->buf == NULL) || (out_data == NULL) || (len == 0u))
    {
        return 0u;
    }

    cap = rb->mask + 1u;
    tail = atomic_load_explicit(&rb->tail, memory_order_relaxed);
    head = atomic_load_explicit(&rb->head, memory_order_acquire);
    avail = (size_t)(head - tail);
    to_read = (len < avail) ? len : avail;

    if (to_read == 0u)
    {
        return 0u;
    }

    idx = tail & rb->mask;
    first = cap - idx;
    if (first > to_read)
    {
        first = to_read;
    }

    memcpy(out_data, &rb->buf[idx], first);
    if (to_read > first)
    {
        memcpy(&out_data[first], &rb->buf[0], to_read - first);
    }

    atomic_store_explicit(&rb->tail, tail + to_read, memory_order_release);
    return to_read;
}

size_t ringbuf_write_span(ringbuf_t *rb, uint8_t **out_ptr)
{
    size_t head = 0u;
    size_t tail = 0u;
    size_t cap = 0u;
    size_t free_bytes = 0u;
    size_t idx = 0u;
    size_t contiguous = 0u;

    if ((rb == NULL) || (rb->buf == NULL) || (out_ptr == NULL))
    {
        return 0u;
    }

    cap = rb->mask + 1u;
    head = atomic_load_explicit(&rb->head, memory_order_relaxed);
    tail = atomic_load_explicit(&rb->tail, memory_order_acquire);
    free_bytes = cap - (size_t)(head - tail);
    if (free_bytes == 0u)
    {
        *out_ptr = NULL;
        return 0u;
    }

    idx = head & rb->mask;
    contiguous = cap - idx;
    *out_ptr = &rb->buf[idx];
    return (free_bytes < contiguous) ? free_bytes : contiguous;
}

void ringbuf_write_commit(ringbuf_t *rb, size_t len)
{
    size_t head = 0u;
    size_t tail = 0u;
    size_t cap = 0u;
    size_t free_bytes = 0u;

    if ((rb == NULL) || (rb->buf == NULL) || (len == 0u))
    {
        return;
    }

    cap = rb->mask + 1u;
    head = atomic_load_explicit(&rb->head, memory_order_relaxed);
    tail = atomic_load_explicit(&rb->tail, memory_order_acquire);
    free_bytes = cap - (size_t)(head - tail);
    CORE_ASSERT(len <= free_bytes);

    atomic_store_explicit(&rb->head, head + len, memory_order_release);
}

size_t ringbuf_read_span(const ringbuf_t *rb, const uint8_t **out_ptr)
{
    size_t head = 0u;
    size_t tail = 0u;
    size_t cap = 0u;
    size_t avail = 0u;
    size_t idx = 0u;
    size_t contiguous = 0u;

    if ((rb == NULL) || (rb->buf == NULL) || (out_ptr == NULL))
    {
        return 0u;
    }

    cap = rb->mask + 1u;
    tail = atomic_load_explicit(&rb->tail, memory_order_relaxed);
    head = atomic_load_explicit(&rb->head, memory_order_acquire);
    avail = (size_t)(head - tail);
    if (avail == 0u)
    {
        *out_ptr = NULL;
        return 0u;
    }

    idx = tail & rb->mask;
    contiguous = cap - idx;
    *out_ptr = &rb->buf[idx];
    return (avail < contiguous) ? avail : contiguous;
}

void ringbuf_read_consume(ringbuf_t *rb, size_t len)
{
    size_t head = 0u;
    size_t tail = 0u;
    size_t avail = 0u;

    if ((rb == NULL) || (rb->buf == NULL) || (len == 0u))
    {
        return;
    }

    tail = atomic_load_explicit(&rb->tail, memory_order_relaxed);
    head = atomic_load_explicit(&rb->head, memory_order_acquire);
    avail = (size_t)(head - tail);
    CORE_ASSERT(len <= avail);

    atomic_store_explicit(&rb->tail, tail + len, memory_order_release);
}
