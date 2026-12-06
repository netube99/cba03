#include "middleware/kv.h"

#include <string.h>

#define KV_LOCK_TIMEOUT_MS 100u

static bool kv_key_is_valid(const char *key)
{
    size_t len = 0u;

    if (key == NULL)
    {
        return false;
    }

    len = strlen(key);
    return (len > 0u) && (len < KV_KEY_MAX_LEN);
}

static kv_slot_t *kv_find_slot(kv_store_t *store, const char *key)
{
    for (size_t i = 0u; i < store->capacity; i++)
    {
        if (store->slots[i].in_use && (strcmp(store->slots[i].key, key) == 0))
        {
            return &store->slots[i];
        }
    }
    return NULL;
}

static kv_slot_t *kv_find_free_slot(kv_store_t *store)
{
    for (size_t i = 0u; i < store->capacity; i++)
    {
        if (!store->slots[i].in_use)
        {
            return &store->slots[i];
        }
    }
    return NULL;
}

static keel_err_t kv_finish_unlock(kv_store_t *store, keel_err_t op_err)
{
    osal_mutex_unlock(&store->lock);
    return op_err;
}

keel_err_t kv_store_init(kv_store_t *store, kv_slot_t *slots, size_t capacity)
{
    keel_err_t err = KEEL_OK;

    if ((store == NULL) || (slots == NULL) || (capacity == 0u))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    memset(slots, 0, sizeof(kv_slot_t) * capacity);
    store->slots = slots;
    store->capacity = capacity;
    store->count = 0u;
    store->initialized = false;

    err = osal_mutex_init(&store->lock);
    if (err != KEEL_OK)
    {
        return err;
    }

    store->initialized = true;
    return KEEL_OK;
}

keel_err_t kv_store_clear(kv_store_t *store)
{
    keel_err_t err = KEEL_OK;

    if ((store == NULL) || (!store->initialized))
    {
        return KEEL_ERR_NOT_INIT;
    }

    err = osal_mutex_lock(&store->lock, KV_LOCK_TIMEOUT_MS);
    if (err != KEEL_OK)
    {
        return err;
    }

    memset(store->slots, 0, sizeof(kv_slot_t) * store->capacity);
    store->count = 0u;

    return kv_finish_unlock(store, KEEL_OK);
}

size_t kv_store_count(kv_store_t *store)
{
    size_t cnt = 0u;

    if ((store == NULL) || (!store->initialized))
    {
        return 0u;
    }

    if (osal_mutex_lock(&store->lock, KV_LOCK_TIMEOUT_MS) != KEEL_OK)
    {
        return 0u;
    }

    cnt = store->count;
    osal_mutex_unlock(&store->lock);
    return cnt;
}

keel_err_t kv_set_bytes(kv_store_t *store, const char *key, const void *data,
                        size_t len)
{
    keel_err_t err = KEEL_OK;
    kv_slot_t *slot = NULL;
    size_t key_len = 0u;

    if ((store == NULL) || (!store->initialized))
    {
        return KEEL_ERR_NOT_INIT;
    }

    if ((!kv_key_is_valid(key)) || (data == NULL) || (len == 0u) ||
        (len > KV_VAL_MAX_LEN))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    err = osal_mutex_lock(&store->lock, KV_LOCK_TIMEOUT_MS);
    if (err != KEEL_OK)
    {
        return err;
    }

    slot = kv_find_slot(store, key);
    if (slot == NULL)
    {
        slot = kv_find_free_slot(store);
        if (slot == NULL)
        {
            return kv_finish_unlock(store, KEEL_ERR_NO_MEM);
        }
        key_len = strlen(key);
        memcpy(slot->key, key, key_len + 1u);
        slot->in_use = true;
        store->count++;
    }

    memcpy(slot->val, data, len);
    slot->val_len = (uint8_t)len;

    return kv_finish_unlock(store, KEEL_OK);
}

keel_err_t kv_get_bytes(kv_store_t *store, const char *key, void *out_data,
                        size_t max_len, size_t *out_len)
{
    keel_err_t err = KEEL_OK;
    kv_slot_t *slot = NULL;

    if ((store == NULL) || (!store->initialized))
    {
        return KEEL_ERR_NOT_INIT;
    }

    if ((!kv_key_is_valid(key)) || (out_data == NULL))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    err = osal_mutex_lock(&store->lock, KV_LOCK_TIMEOUT_MS);
    if (err != KEEL_OK)
    {
        return err;
    }

    slot = kv_find_slot(store, key);
    if (slot == NULL)
    {
        return kv_finish_unlock(store, KEEL_ERR_NOT_FOUND);
    }

    if (max_len < (size_t)slot->val_len)
    {
        return kv_finish_unlock(store, KEEL_ERR_BUFFER_TOO_SMALL);
    }

    memcpy(out_data, slot->val, slot->val_len);
    if (out_len != NULL)
    {
        *out_len = (size_t)slot->val_len;
    }

    return kv_finish_unlock(store, KEEL_OK);
}

keel_err_t kv_set_u32(kv_store_t *store, const char *key, uint32_t value)
{
    return kv_set_bytes(store, key, &value, sizeof(value));
}

keel_err_t kv_get_u32(kv_store_t *store, const char *key, uint32_t *out_value)
{
    size_t len = 0u;
    uint32_t tmp = 0u;
    keel_err_t err = KEEL_OK;

    if (out_value == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }

    err = kv_get_bytes(store, key, &tmp, sizeof(tmp), &len);
    if (err != KEEL_OK)
    {
        return err;
    }

    if (len != sizeof(tmp))
    {
        return KEEL_ERR_STATE;
    }

    *out_value = tmp;
    return KEEL_OK;
}

keel_err_t kv_add_u32(kv_store_t *store, const char *key, uint32_t delta,
                      uint32_t *out_new_value)
{
    keel_err_t err = KEEL_OK;
    kv_slot_t *slot = NULL;
    uint32_t val = 0u;

    if ((store == NULL) || (!store->initialized))
    {
        return KEEL_ERR_NOT_INIT;
    }

    if (!kv_key_is_valid(key))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    err = osal_mutex_lock(&store->lock, KV_LOCK_TIMEOUT_MS);
    if (err != KEEL_OK)
    {
        return err;
    }

    slot = kv_find_slot(store, key);
    if (slot == NULL)
    {
        return kv_finish_unlock(store, KEEL_ERR_NOT_FOUND);
    }
    if (slot->val_len != sizeof(val))
    {
        return kv_finish_unlock(store, KEEL_ERR_STATE);
    }

    memcpy(&val, slot->val, sizeof(val));
    val += delta;
    memcpy(slot->val, &val, sizeof(val));

    if (out_new_value != NULL)
    {
        *out_new_value = val;
    }

    return kv_finish_unlock(store, KEEL_OK);
}

keel_err_t kv_delete(kv_store_t *store, const char *key)
{
    keel_err_t err = KEEL_OK;
    kv_slot_t *slot = NULL;

    if ((store == NULL) || (!store->initialized))
    {
        return KEEL_ERR_NOT_INIT;
    }

    if (!kv_key_is_valid(key))
    {
        return KEEL_ERR_INVALID_ARG;
    }

    err = osal_mutex_lock(&store->lock, KV_LOCK_TIMEOUT_MS);
    if (err != KEEL_OK)
    {
        return err;
    }

    slot = kv_find_slot(store, key);
    if (slot == NULL)
    {
        return kv_finish_unlock(store, KEEL_ERR_NOT_FOUND);
    }

    memset(slot, 0, sizeof(*slot));
    store->count--;

    return kv_finish_unlock(store, KEEL_OK);
}
