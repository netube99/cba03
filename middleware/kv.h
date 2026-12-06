#ifndef MIDDLEWARE_KV_H
#define MIDDLEWARE_KV_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "core/err.h"
#include "core/types.h"
#include "core/osal.h"

#ifdef __cplusplus
extern "C"
{
#endif

#define KV_KEY_MAX_LEN 16u
#define KV_VAL_MAX_LEN 16u

typedef struct
{
    char key[KV_KEY_MAX_LEN];
    uint8_t val[KV_VAL_MAX_LEN];
    uint8_t val_len;
    bool in_use;
} kv_slot_t;

typedef struct
{
    kv_slot_t *slots;
    size_t capacity;
    size_t count;
    osal_mutex_t lock;
    bool initialized;
} kv_store_t;

/**
 * @brief Initialize a statically allocated, thread-safe key-value store.
 * @param store    Non-NULL store instance.
 * @param slots    Caller-provided static slot array.
 * @param capacity Number of entries in @p slots (> 0).
 */
CORE_NODISCARD keel_err_t kv_store_init(kv_store_t *store, kv_slot_t *slots,
                                        size_t capacity);

/**
 * @brief Reset all entries in the store (keeps the store initialized).
 */
CORE_NODISCARD keel_err_t kv_store_clear(kv_store_t *store);

/**
 * @brief Return the number of active entries currently stored.
 */
size_t kv_store_count(kv_store_t *store);

/**
 * @brief Insert or update a raw byte value for @p key.
 */
CORE_NODISCARD keel_err_t kv_set_bytes(kv_store_t *store, const char *key,
                                       const void *data, size_t len);

/**
 * @brief Read a raw byte value for @p key.
 */
CORE_NODISCARD keel_err_t kv_get_bytes(kv_store_t *store, const char *key,
                                       void *out_data, size_t max_len,
                                       size_t *out_len);

/**
 * @brief Insert or update a uint32_t value for @p key.
 */
CORE_NODISCARD keel_err_t kv_set_u32(kv_store_t *store, const char *key,
                                     uint32_t value);

/**
 * @brief Read a uint32_t value for @p key.
 */
CORE_NODISCARD keel_err_t kv_get_u32(kv_store_t *store, const char *key,
                                     uint32_t *out_value);

/**
 * @brief Atomically add @p delta to an existing uint32_t key (thread-safe RMW).
 */
CORE_NODISCARD keel_err_t kv_add_u32(kv_store_t *store, const char *key,
                                     uint32_t delta, uint32_t *out_new_value);

/**
 * @brief Delete an entry by @p key.
 */
CORE_NODISCARD keel_err_t kv_delete(kv_store_t *store, const char *key);

#ifdef __cplusplus
}
#endif

#endif /* MIDDLEWARE_KV_H */
