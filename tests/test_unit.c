#include "core/assert.h"
#include "core/err.h"
#include "core/fw_info.h"
#include "core/log.h"
#include "core/osal.h"
#include "core/ringbuf.h"
#include "core/types.h"
#include "drivers/led.h"
#include "host_port.h"
#include "middleware/kv.h"
#include "bsp/bsp.h"

#include <limits.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef KEEL_USE_FREERTOS
#include "FreeRTOS.h"
#include "task.h"

CORE_NORETURN void bsp_fatal(keel_err_t err)
{
    UNUSED(err);
    abort();
}
#endif

#define TEST_ASSERT(cond)                                                    \
    do                                                                       \
    {                                                                        \
        if (!(cond))                                                         \
        {                                                                    \
            (void)fprintf(stderr, "TEST_ASSERT failed: %s (%s:%d)\n", #cond, \
                          __FILE__, __LINE__);                               \
            abort();                                                         \
        }                                                                    \
    } while (0)

typedef struct
{
    char buf[512];
    size_t len;
    uint32_t calls;
} test_log_cap_t;

typedef struct
{
    bool allow;
    uint32_t lock_calls;
    uint32_t unlock_calls;
} test_log_lock_state_t;

typedef struct
{
    osal_sem_t *sem;
    uint32_t wfi_calls;
    uint32_t give_on_call;
    uint32_t step_ms;
    bool all_masked;
} test_wfi_state_t;

static jmp_buf g_assert_jmp;
static uint32_t g_assert_hits = 0u;

static void test_assert_hook(const char *file, uint32_t line, const char *expr)
{
    UNUSED(file);
    UNUSED(line);
    UNUSED(expr);
    g_assert_hits++;
    longjmp(g_assert_jmp, 1);
}

static void test_log_sink(const char *data, size_t len, const void *ctx)
{
    test_log_cap_t *cap = (test_log_cap_t *)(uintptr_t)ctx;
    TEST_ASSERT(cap != NULL);
    if (cap->len + len < sizeof(cap->buf))
    {
        memcpy(&cap->buf[cap->len], data, len);
        cap->len += len;
        cap->buf[cap->len] = '\0';
    }
    cap->calls++;
}

static bool test_log_lock_fn(void *ctx)
{
    test_log_lock_state_t *st = (test_log_lock_state_t *)ctx;
    TEST_ASSERT(st != NULL);
    st->lock_calls++;
    return st->allow;
}

static void test_log_unlock_fn(void *ctx)
{
    test_log_lock_state_t *st = (test_log_lock_state_t *)ctx;
    TEST_ASSERT(st != NULL);
    st->unlock_calls++;
}

static uint32_t test_tick_42(void)
{
    return 42u;
}

static void test_wfi_sim_isr(bool irq_was_masked, void *ctx)
{
    test_wfi_state_t *st = (test_wfi_state_t *)ctx;

    TEST_ASSERT(st != NULL);
    if (!irq_was_masked)
    {
        st->all_masked = false;
    }
    st->wfi_calls++;
    if (st->step_ms > 0u)
    {
        host_time_advance_ms(st->step_ms);
    }
    if ((st->sem != NULL) && (st->give_on_call > 0u) &&
        (st->wfi_calls == st->give_on_call))
    {
        TEST_ASSERT(osal_sem_give_from_isr(st->sem) == KEEL_OK);
    }
}

static void test_err_str(void)
{
    TEST_ASSERT(strcmp(keel_err_str(KEEL_OK), "OK") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_FAIL), "FAIL") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_INVALID_ARG), "INVALID_ARG") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_TIMEOUT), "TIMEOUT") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_BUSY), "BUSY") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_NOT_SUPPORTED), "NOT_SUPPORTED") ==
                0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_NOT_INIT), "NOT_INIT") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_NO_MEM), "NO_MEM") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_NOT_FOUND), "NOT_FOUND") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_EMPTY), "EMPTY") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_BUFFER_TOO_SMALL),
                       "BUFFER_TOO_SMALL") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_IO), "IO") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_CRC), "CRC") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_STATE), "STATE") == 0);
    TEST_ASSERT(
        strcmp(keel_err_str(KEEL_ERR_ALREADY_EXISTS), "ALREADY_EXISTS") == 0);
}

static void test_fw_info(void)
{
    const fw_info_t *info = fw_info_get();
    size_t time_len = 0u;

    TEST_ASSERT(info != NULL);
    TEST_ASSERT(info->magic == FW_INFO_MAGIC);
    TEST_ASSERT(info->struct_version == FW_INFO_STRUCT_VERSION);
    TEST_ASSERT(info->image_type == (uint32_t)FW_IMAGE_TYPE_APP);
    TEST_ASSERT(strlen(info->board) > 0u);
    TEST_ASSERT(strlen(info->git_hash) > 0u);
    time_len = strlen(info->build_time);
    TEST_ASSERT((time_len > 0u) &&
                ((info->build_time[time_len - 1u] == 'Z') ||
                 (strcmp(info->build_time, "unknown") == 0)));
}

static void test_log(void)
{
    static test_log_cap_t cap;
    static test_log_cap_t panic_cap;
    static char long_msg[260];
    test_log_lock_state_t lock_st = {true, 0u, 0u};

    memset(&cap, 0, sizeof(cap));
    memset(&panic_cap, 0, sizeof(panic_cap));

    log_init(test_log_sink, &cap, test_tick_42);
    log_set_level(LOG_LEVEL_WARN);
    TEST_ASSERT(log_get_level() == LOG_LEVEL_WARN);

    LOG_I("t", "suppressed");
    TEST_ASSERT(cap.calls == 0u);

    /* Verify standard & extended C17 specifiers (%zu, %lld, %.4s, %-5s, INT_MIN)
     * do not misalign subsequent varargs */
    LOG_W("t", "z=%zu ll=%lld s=%.4s %-5s tail=%d", (size_t)1234u,
          -9876543210LL, "abcdef", "hi", 77);
    TEST_ASSERT(cap.calls == 1u);
    TEST_ASSERT(
        strstr(
            cap.buf,
            "[    42][W][t] z=1234 ll=-9876543210 s=abcd hi    tail=77\r\n") !=
        NULL);

    {
        const char *volatile null_str = NULL;
        memset(&cap, 0, sizeof(cap));
        LOG_E("t", "min=%d null=%s hex=0x%08lx %%", INT_MIN, null_str,
              0x12ABul);
        TEST_ASSERT(cap.calls == 1u);
        TEST_ASSERT(
            strstr(cap.buf,
                   "min=-2147483648 null=(null) hex=0x000012ab %\r\n") != NULL);
    }

    /* Truncation check at lean default 128-byte line buffer */
    memset(&cap, 0, sizeof(cap));
    memset(long_msg, 'A', sizeof(long_msg) - 1u);
    long_msg[sizeof(long_msg) - 1u] = '\0';
    LOG_E("tag", "%s", long_msg);
    TEST_ASSERT(cap.calls == 1u);
    TEST_ASSERT(cap.len == 128u);
    TEST_ASSERT(cap.buf[cap.len - 3u] == '~');
    TEST_ASSERT(cap.buf[cap.len - 2u] == '\r');
    TEST_ASSERT(cap.buf[cap.len - 1u] == '\n');

    /* Serialization lock hook & lockless panic mode bypass */
    memset(&cap, 0, sizeof(cap));
    log_set_lock(test_log_lock_fn, test_log_unlock_fn, &lock_st);
    LOG_E("lk", "ok");
    TEST_ASSERT((cap.calls == 1u) && (lock_st.lock_calls == 1u) &&
                (lock_st.unlock_calls == 1u));

    lock_st.allow = false;
    LOG_E("lk", "dropped");
    TEST_ASSERT((cap.calls == 1u) && (lock_st.lock_calls == 2u) &&
                (lock_st.unlock_calls == 1u));

    log_enter_panic_mode(test_log_sink, &panic_cap);
    LOG_E("panic", "bypass_lock");
    TEST_ASSERT((panic_cap.calls == 1u) && (lock_st.lock_calls == 2u));
    TEST_ASSERT(strstr(panic_cap.buf, "bypass_lock") != NULL);

    log_set_lock(NULL, NULL, NULL);
    log_init(NULL, NULL, NULL);
}

static void test_ringbuf(void)
{
    uint8_t storage[8];
    uint8_t out[8];
    ringbuf_t rb;
    uint8_t b = 0u;
    const uint8_t msg[5] = {1u, 2u, 3u, 4u, 5u};
    uint8_t *wptr = NULL;
    const uint8_t *rptr = NULL;
    size_t span = 0u;

    TEST_ASSERT(ringbuf_init(NULL, storage, sizeof(storage)) ==
                KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(ringbuf_init(&rb, NULL, sizeof(storage)) ==
                KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(ringbuf_init(&rb, storage, 0u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(ringbuf_init(&rb, storage, 1u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(ringbuf_init(&rb, storage, 6u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(ringbuf_init(&rb, storage, sizeof(storage)) == KEEL_OK);
    TEST_ASSERT(ringbuf_avail(&rb) == 0u);
    TEST_ASSERT(ringbuf_free(&rb) == 8u);
    TEST_ASSERT(ringbuf_pop(&rb, &b) == KEEL_ERR_EMPTY);

    /* Exercise 2-segment memcpy wraparound across multiple write/read cycles */
    for (uint8_t round = 0u; round < 5u; round++)
    {
        TEST_ASSERT(ringbuf_write(&rb, msg, 5u) == 5u);
        TEST_ASSERT(ringbuf_read(&rb, out, 5u) == 5u);
        TEST_ASSERT((out[0] == 1u) && (out[1] == 2u) && (out[4] == 5u));
    }

    TEST_ASSERT(ringbuf_write(&rb, msg, 5u) == 5u);
    TEST_ASSERT(ringbuf_avail(&rb) == 5u);
    TEST_ASSERT(ringbuf_free(&rb) == 3u);
    TEST_ASSERT(ringbuf_write(&rb, msg, 5u) == 3u);
    TEST_ASSERT(ringbuf_push(&rb, 99u) == KEEL_ERR_NO_MEM);

    TEST_ASSERT(ringbuf_read(&rb, out, 4u) == 4u);
    TEST_ASSERT((out[0] == 1u) && (out[3] == 4u));
    TEST_ASSERT(ringbuf_write(&rb, msg, 4u) == 4u);
    TEST_ASSERT(ringbuf_avail(&rb) == 8u);

    /* Zero-copy DMA span API across wraparound */
    ringbuf_clear(&rb);
    TEST_ASSERT(ringbuf_write(&rb, msg, 5u) == 5u);
    TEST_ASSERT(ringbuf_read(&rb, out, 3u) == 3u);
    /* head=5, tail=3 -> contiguous writable span at [5..8) is 3 bytes */
    span = ringbuf_write_span(&rb, &wptr);
    TEST_ASSERT((span == 3u) && (wptr == &storage[5]));
    wptr[0] = 0xAAu;
    wptr[1] = 0xBBu;
    wptr[2] = 0xCCu;
    ringbuf_write_commit(&rb, 3u);
    /* Next writable span wraps to [0..3) = 3 bytes */
    span = ringbuf_write_span(&rb, &wptr);
    TEST_ASSERT((span == 3u) && (wptr == &storage[0]));
    wptr[0] = 0xDDu;
    ringbuf_write_commit(&rb, 1u);

    /* Readable span starts at tail=3 -> [3..8) = 5 bytes */
    span = ringbuf_read_span(&rb, &rptr);
    TEST_ASSERT((span == 5u) && (rptr == &storage[3]));
    TEST_ASSERT((rptr[0] == 4u) && (rptr[1] == 5u) && (rptr[2] == 0xAAu) &&
                (rptr[4] == 0xCCu));
    ringbuf_read_consume(&rb, 5u);
    /* Next readable span wraps to [0..1) = 1 byte */
    span = ringbuf_read_span(&rb, &rptr);
    TEST_ASSERT((span == 1u) && (rptr == &storage[0]) && (rptr[0] == 0xDDu));
    ringbuf_read_consume(&rb, 1u);
    TEST_ASSERT(ringbuf_avail(&rb) == 0u);
}

typedef struct
{
    bool level_high;
    uint32_t init_calls;
    uint32_t write_calls;
    uint32_t toggle_calls;
} test_led_hw_t;

static keel_err_t test_led_hw_init(void *ctx)
{
    test_led_hw_t *hw = (test_led_hw_t *)ctx;
    if (hw == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    hw->init_calls++;
    return KEEL_OK;
}

static keel_err_t test_led_hw_write(void *ctx, bool level_high)
{
    test_led_hw_t *hw = (test_led_hw_t *)ctx;
    if (hw == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    hw->level_high = level_high;
    hw->write_calls++;
    return KEEL_OK;
}

static keel_err_t test_led_hw_toggle(void *ctx)
{
    test_led_hw_t *hw = (test_led_hw_t *)ctx;
    if (hw == NULL)
    {
        return KEEL_ERR_INVALID_ARG;
    }
    hw->level_high = !hw->level_high;
    hw->toggle_calls++;
    return KEEL_OK;
}

static void test_led_driver(void)
{
    static const drv_led_ops_t ops_with_toggle = {
        .init = test_led_hw_init,
        .write = test_led_hw_write,
        .toggle = test_led_hw_toggle,
    };
    static const drv_led_ops_t ops_write_only = {
        .init = NULL,
        .write = test_led_hw_write,
        .toggle = NULL,
    };
    test_led_hw_t hw_hi = {false, 0u, 0u, 0u};
    test_led_hw_t hw_lo = {false, 0u, 0u, 0u};
    drv_led_t led_hi = {
        .ops = &ops_with_toggle,
        .ctx = &hw_hi,
        .active_low = false,
        .is_on = false,
    };
    drv_led_t led_lo = {
        .ops = &ops_write_only,
        .ctx = &hw_lo,
        .active_low = true,
        .is_on = false,
    };
    drv_led_t led_invalid = {
        .ops = NULL,
        .ctx = NULL,
        .active_low = false,
        .is_on = false,
    };

    TEST_ASSERT(drv_led_init(NULL) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(drv_led_init(&led_invalid) == KEEL_ERR_INVALID_ARG);

    TEST_ASSERT(drv_led_init(&led_hi) == KEEL_OK);
    TEST_ASSERT(hw_hi.init_calls == 1u);
    TEST_ASSERT(!hw_hi.level_high);
    TEST_ASSERT(!led_hi.is_on);

    TEST_ASSERT(drv_led_set(&led_hi, true) == KEEL_OK);
    TEST_ASSERT(hw_hi.level_high);
    TEST_ASSERT(led_hi.is_on);

    TEST_ASSERT(drv_led_toggle(&led_hi) == KEEL_OK);
    TEST_ASSERT(hw_hi.toggle_calls == 1u);
    TEST_ASSERT(!hw_hi.level_high);
    TEST_ASSERT(!led_hi.is_on);

    TEST_ASSERT(drv_led_init(&led_lo) == KEEL_OK);
    TEST_ASSERT(hw_lo.level_high);
    TEST_ASSERT(!led_lo.is_on);

    TEST_ASSERT(drv_led_set(&led_lo, true) == KEEL_OK);
    TEST_ASSERT(!hw_lo.level_high);
    TEST_ASSERT(led_lo.is_on);

    TEST_ASSERT(drv_led_toggle(&led_lo) == KEEL_OK);
    TEST_ASSERT(hw_lo.level_high);
    TEST_ASSERT(!led_lo.is_on);
}

static void test_time_and_osal_delay(void)
{
    uint32_t last_wake = 0u;

    /* Deterministic fake-tick tests including 32-bit wraparound */
    host_time_set_fake_mode(true, 0xFFFFFFFCu);
    last_wake = osal_get_tick_ms();
    host_time_advance_ms(2u);
    osal_delay_until(&last_wake, 10u);
    TEST_ASSERT(last_wake == 6u);
    TEST_ASSERT(osal_get_tick_ms() == 6u);

    /* Overrun case */
    host_time_advance_ms(25u);
    osal_delay_until(&last_wake, 10u);
    TEST_ASSERT(last_wake == 31u);
    host_time_set_fake_mode(false, 0u);

    TEST_ASSERT(host_time_init() == KEEL_OK);
}

static void test_assert_mechanism(void)
{
    CORE_STATIC_ASSERT(sizeof(uint32_t) == 4u, "uint32_t must be 4 bytes");
    core_assert_set_handler(test_assert_hook);
    CORE_ASSERT(1u == 1u);
    TEST_ASSERT(g_assert_hits == 0u);

    if (setjmp(g_assert_jmp) == 0)
    {
        CORE_ASSERT(0u == 1u);
        TEST_ASSERT(0);
    }
    TEST_ASSERT(g_assert_hits == 1u);
    core_assert_set_handler(NULL);
}

static void test_kv_store(void)
{
    kv_store_t kv;
    kv_slot_t slots[2];
    uint32_t u32_val = 0u;
    uint8_t raw_in[3] = {0x11u, 0x22u, 0x33u};
    uint8_t raw_out[4] = {0u};
    size_t raw_len = 0u;

    TEST_ASSERT(kv_store_init(NULL, slots, 2u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(kv_store_init(&kv, NULL, 2u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(kv_store_init(&kv, slots, 0u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(kv_store_init(&kv, slots, 2u) == KEEL_OK);
    TEST_ASSERT(kv_store_count(&kv) == 0u);

    TEST_ASSERT(kv_set_u32(&kv, "", 1u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(kv_set_u32(&kv, "k1", 42u) == KEEL_OK);
    TEST_ASSERT(kv_get_u32(&kv, "k1", &u32_val) == KEEL_OK);
    TEST_ASSERT(u32_val == 42u);

    TEST_ASSERT(kv_add_u32(&kv, "k1", 8u, &u32_val) == KEEL_OK);
    TEST_ASSERT(u32_val == 50u);

    TEST_ASSERT(kv_set_bytes(&kv, "blob", raw_in, sizeof(raw_in)) == KEEL_OK);
    TEST_ASSERT(kv_store_count(&kv) == 2u);
    TEST_ASSERT(kv_set_u32(&kv, "overflow", 1u) == KEEL_ERR_NO_MEM);

    TEST_ASSERT(kv_get_bytes(&kv, "blob", raw_out, 2u, &raw_len) ==
                KEEL_ERR_BUFFER_TOO_SMALL);
    TEST_ASSERT(kv_get_u32(&kv, "blob", &u32_val) == KEEL_ERR_STATE);
    TEST_ASSERT(kv_add_u32(&kv, "blob", 1u, &u32_val) == KEEL_ERR_STATE);
    TEST_ASSERT(kv_get_bytes(&kv, "blob", raw_out, sizeof(raw_out), &raw_len) ==
                KEEL_OK);
    TEST_ASSERT((raw_len == sizeof(raw_in)) && (raw_out[0] == 0x11u) &&
                (raw_out[2] == 0x33u));

    TEST_ASSERT(kv_delete(&kv, "k1") == KEEL_OK);
    TEST_ASSERT(kv_delete(&kv, "k1") == KEEL_ERR_NOT_FOUND);
    TEST_ASSERT(kv_store_count(&kv) == 1u);
    TEST_ASSERT(kv_get_u32(&kv, "k1", &u32_val) == KEEL_ERR_NOT_FOUND);
    TEST_ASSERT(kv_add_u32(&kv, "k1", 1u, &u32_val) == KEEL_ERR_NOT_FOUND);

    TEST_ASSERT(kv_store_clear(&kv) == KEEL_OK);
    TEST_ASSERT(kv_store_count(&kv) == 0u);
}

static void test_osal_sync(void)
{
    osal_sem_t sem;
    test_wfi_state_t wfi_st = {NULL, 0u, 0u, 0u, true};

#ifndef KEEL_USE_FREERTOS
    /* Baremetal OSAL storage must stay compact (no 104-byte FreeRTOS bloat) */
    CORE_STATIC_ASSERT(sizeof(osal_mutex_t) <= (2u * sizeof(uintptr_t)),
                       "baremetal osal_mutex_t unexpectedly bloated");
#endif

    TEST_ASSERT(osal_sem_init(NULL, 0u, 1u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(osal_sem_init(&sem, 2u, 1u) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(osal_sem_init(&sem, 0u, 2u) == KEEL_OK);
    TEST_ASSERT(osal_sem_take(&sem, 0u) == KEEL_ERR_TIMEOUT);
    TEST_ASSERT(osal_sem_give(&sem) == KEEL_OK);
    TEST_ASSERT(osal_sem_give_from_isr(&sem) == KEEL_OK);
    TEST_ASSERT(osal_sem_give(&sem) == KEEL_ERR_NO_MEM);
    TEST_ASSERT(osal_sem_take(&sem, 0u) == KEEL_OK);
    TEST_ASSERT(osal_sem_take(&sem, 0u) == KEEL_OK);
    TEST_ASSERT(osal_sem_take(&sem, 0u) == KEEL_ERR_TIMEOUT);

    /* Contract test 1: IRQ-masked WFI eliminates lost wakeups (Stage 1-3 & baremetal) */
    host_time_set_fake_mode(true, 100u);
    wfi_st.sem = &sem;
    wfi_st.wfi_calls = 0u;
    wfi_st.give_on_call = 1u;
    wfi_st.step_ms = 1u;
    wfi_st.all_masked = true;
    host_osal_set_wfi_hook(test_wfi_sim_isr, &wfi_st);
    TEST_ASSERT(osal_sem_take(&sem, 50u) == KEEL_OK);
    TEST_ASSERT(wfi_st.wfi_calls == 1u);
    TEST_ASSERT(wfi_st.all_masked);
    TEST_ASSERT(!host_osal_is_irq_masked());

    /* Contract test 2: Pre-scheduler timeout must wait full duration, not 0 ticks */
    wfi_st.sem = &sem;
    wfi_st.wfi_calls = 0u;
    wfi_st.give_on_call = 0u;
    wfi_st.step_ms = 10u;
    wfi_st.all_masked = true;
    TEST_ASSERT(osal_sem_take(&sem, 25u) == KEEL_ERR_TIMEOUT);
    TEST_ASSERT(wfi_st.wfi_calls == 3u);
    TEST_ASSERT(wfi_st.all_masked);
    TEST_ASSERT(!host_osal_is_irq_masked());

    host_osal_set_wfi_hook(NULL, NULL);
    host_time_set_fake_mode(false, 0u);
    TEST_ASSERT(host_time_init() == KEEL_OK);

    /* Verify osal_mutex_unlock triggers CORE_ASSERT on invalid handle */
    g_assert_hits = 0u;
    core_assert_set_handler(test_assert_hook);
    if (setjmp(g_assert_jmp) == 0)
    {
        osal_mutex_unlock(NULL);
        TEST_ASSERT(0);
    }
    TEST_ASSERT(g_assert_hits == 1u);
    core_assert_set_handler(NULL);
}

#ifdef KEEL_USE_FREERTOS
#define TEST_CONC_ITERS 200u
#define TEST_CONC_STACK_WORDS 192u
#define TEST_RB_TOTAL_BYTES 1024u

static kv_store_t g_conc_kv;
static kv_slot_t g_conc_slots[2];
static osal_sem_t g_conc_done_sem;
static ringbuf_t g_conc_rb;
static uint8_t g_conc_rb_storage[32];
static uint32_t g_pre_sched_tick_ms = 0u;

static StaticTask_t g_conc_t1;
static StaticTask_t g_conc_t2;
static StaticTask_t g_conc_rb_prod;
static StaticTask_t g_conc_rb_cons;
static StaticTask_t g_conc_coord;
static StackType_t g_conc_stack1[TEST_CONC_STACK_WORDS];
static StackType_t g_conc_stack2[TEST_CONC_STACK_WORDS];
static StackType_t g_conc_stack_rb_prod[TEST_CONC_STACK_WORDS];
static StackType_t g_conc_stack_rb_cons[TEST_CONC_STACK_WORDS];
static StackType_t g_conc_stack_coord[TEST_CONC_STACK_WORDS];

static void test_conc_worker(void *arg)
{
    UNUSED(arg);
    for (uint32_t i = 0u; i < TEST_CONC_ITERS; i++)
    {
        TEST_ASSERT(kv_add_u32(&g_conc_kv, "cnt", 1u, NULL) == KEEL_OK);
        if ((i & 7u) == 0u)
        {
            osal_yield();
        }
    }
    TEST_ASSERT(osal_sem_give(&g_conc_done_sem) == KEEL_OK);
    for (;;)
    {
        osal_delay_ms(100u);
    }
}

static void test_conc_rb_producer(void *arg)
{
    size_t sent = 0u;

    UNUSED(arg);
    while (sent < TEST_RB_TOTAL_BYTES)
    {
        uint8_t *wptr = NULL;
        size_t span = ringbuf_write_span(&g_conc_rb, &wptr);
        if (span > 0u)
        {
            size_t rem = TEST_RB_TOTAL_BYTES - sent;
            size_t chunk = (span < rem) ? span : rem;
            if (chunk > 7u)
            {
                chunk = 7u;
            }
            for (size_t i = 0u; i < chunk; i++)
            {
                wptr[i] = (uint8_t)((sent + i) & 0xFFu);
            }
            ringbuf_write_commit(&g_conc_rb, chunk);
            sent += chunk;
        }
        else
        {
            osal_yield();
        }
    }
    TEST_ASSERT(osal_sem_give(&g_conc_done_sem) == KEEL_OK);
    for (;;)
    {
        osal_delay_ms(100u);
    }
}

static void test_conc_rb_consumer(void *arg)
{
    size_t recvd = 0u;

    UNUSED(arg);
    while (recvd < TEST_RB_TOTAL_BYTES)
    {
        const uint8_t *rptr = NULL;
        size_t span = ringbuf_read_span(&g_conc_rb, &rptr);
        if (span > 0u)
        {
            for (size_t i = 0u; i < span; i++)
            {
                TEST_ASSERT(rptr[i] == (uint8_t)((recvd + i) & 0xFFu));
            }
            ringbuf_read_consume(&g_conc_rb, span);
            recvd += span;
        }
        else
        {
            osal_yield();
        }
    }
    TEST_ASSERT(osal_sem_give(&g_conc_done_sem) == KEEL_OK);
    for (;;)
    {
        osal_delay_ms(100u);
    }
}

static void test_conc_coordinator(void *arg)
{
    uint32_t final_val = 0u;
    uint32_t post_sched_tick = osal_get_tick_ms();

    UNUSED(arg);
    /* Verify tick never jumps backward across Stage 3 -> Stage 4 transition */
    TEST_ASSERT(post_sched_tick >= g_pre_sched_tick_ms);

    for (uint32_t i = 0u; i < 4u; i++)
    {
        TEST_ASSERT(osal_sem_take(&g_conc_done_sem, 5000u) == KEEL_OK);
    }
    TEST_ASSERT(kv_get_u32(&g_conc_kv, "cnt", &final_val) == KEEL_OK);
    TEST_ASSERT(final_val == (TEST_CONC_ITERS * 2u));
    TEST_ASSERT(ringbuf_avail(&g_conc_rb) == 0u);
    vTaskEndScheduler();
    for (;;)
    {
        osal_delay_ms(100u);
    }
}

static void test_rtos_concurrency(void)
{
    TEST_ASSERT(kv_store_init(&g_conc_kv, g_conc_slots, 2u) == KEEL_OK);
    TEST_ASSERT(kv_set_u32(&g_conc_kv, "cnt", 0u) == KEEL_OK);
    TEST_ASSERT(osal_sem_init(&g_conc_done_sem, 0u, 4u) == KEEL_OK);
    TEST_ASSERT(ringbuf_init(&g_conc_rb, g_conc_rb_storage,
                             sizeof(g_conc_rb_storage)) == KEEL_OK);

    osal_delay_ms(5u);
    g_pre_sched_tick_ms = osal_get_tick_ms();
    TEST_ASSERT(g_pre_sched_tick_ms >= 5u);

    TEST_ASSERT(xTaskCreateStatic(test_conc_worker, "w1", TEST_CONC_STACK_WORDS,
                                  NULL, 1u, g_conc_stack1, &g_conc_t1) != NULL);
    TEST_ASSERT(xTaskCreateStatic(test_conc_worker, "w2", TEST_CONC_STACK_WORDS,
                                  NULL, 1u, g_conc_stack2, &g_conc_t2) != NULL);
    TEST_ASSERT(xTaskCreateStatic(
                    test_conc_rb_producer, "rbp", TEST_CONC_STACK_WORDS, NULL,
                    1u, g_conc_stack_rb_prod, &g_conc_rb_prod) != NULL);
    TEST_ASSERT(xTaskCreateStatic(
                    test_conc_rb_consumer, "rbc", TEST_CONC_STACK_WORDS, NULL,
                    1u, g_conc_stack_rb_cons, &g_conc_rb_cons) != NULL);
    TEST_ASSERT(xTaskCreateStatic(test_conc_coordinator, "coord",
                                  TEST_CONC_STACK_WORDS, NULL, 2u,
                                  g_conc_stack_coord, &g_conc_coord) != NULL);
    vTaskStartScheduler();
}
#else
static void test_rtos_concurrency(void)
{
}
#endif

int main(void)
{
    test_assert_mechanism();
    test_err_str();
    test_fw_info();
    test_log();
    test_ringbuf();
    test_led_driver();
    test_time_and_osal_delay();
    test_kv_store();
    test_osal_sync();
    test_rtos_concurrency();
    (void)printf("All unit tests passed.\n");
    return 0;
}
