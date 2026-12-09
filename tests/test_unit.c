#include "core/assert.h"
#include "core/boot_handoff.h"
#include "core/crc32.h"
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
#include "tests/test_harness.h"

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
    if ((st->sem != NULL) && (st->give_on_call > 0u) && (st->wfi_calls == st->give_on_call))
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
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_NOT_SUPPORTED), "NOT_SUPPORTED") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_NOT_INIT), "NOT_INIT") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_NO_MEM), "NO_MEM") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_NOT_FOUND), "NOT_FOUND") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_EMPTY), "EMPTY") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_BUFFER_TOO_SMALL), "BUFFER_TOO_SMALL") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_IO), "IO") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_CRC), "CRC") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_STATE), "STATE") == 0);
    TEST_ASSERT(strcmp(keel_err_str(KEEL_ERR_ALREADY_EXISTS), "ALREADY_EXISTS") == 0);
}

static void test_crc32(void)
{
    static const uint8_t check_vec[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    uint32_t stream = core_crc32_init();

    TEST_ASSERT_EQ_U32(core_crc32(check_vec, sizeof(check_vec)), 0xCBF43926u);
    stream = core_crc32_update(stream, &check_vec[0], 4u);
    stream = core_crc32_update(stream, &check_vec[4], 5u);
    TEST_ASSERT_EQ_U32(core_crc32_final(stream), 0xCBF43926u);
    TEST_ASSERT_EQ_U32(core_crc32(check_vec, 0u), 0x00000000u);
}

static void test_fw_info(void)
{
    const fw_info_t *info = fw_info_get();
    fw_info_t decoded;
    uint8_t ext_buf[160];
    uint8_t short_buf[24];
    size_t time_len = 0u;

    TEST_ASSERT(info != NULL);
    TEST_ASSERT_EQ_U32(info->magic, FW_INFO_MAGIC);
    TEST_ASSERT_EQ_U32(info->abi_major, FW_INFO_ABI_MAJOR);
    TEST_ASSERT_EQ_U32(info->struct_size, (uint32_t)sizeof(fw_info_t));
    TEST_ASSERT(FW_INFO_HAS_FIELD(info, build_time));
    TEST_ASSERT(info->fw_id > 0u);
    TEST_ASSERT(strlen(info->target) > 0u);
    TEST_ASSERT(strlen(info->board) > 0u);
    TEST_ASSERT(strlen(info->git_hash) > 0u);
    time_len = strlen(info->build_time);
    TEST_ASSERT((time_len > 0u) && ((info->build_time[time_len - 1u] == 'Z') ||
                                    (strcmp(info->build_time, "unknown") == 0)));

    /* 1. Round-trip decode of compiled-in .fw_info record */
    TEST_ASSERT(fw_info_decode_raw((const uint8_t *)info, sizeof(*info), &decoded));
    TEST_ASSERT(memcmp(&decoded, info, sizeof(*info)) == 0);

    /* 2. Forward compat: Old Boot (128 B) decodes New App (160 B appended fields) */
    (void)memset(ext_buf, 0x5Au, sizeof(ext_buf));
    (void)memcpy(ext_buf, info, sizeof(*info));
    {
        uint16_t ext_size = 160u;
        (void)memcpy(&ext_buf[6], &ext_size, sizeof(ext_size));
    }
    TEST_ASSERT(fw_info_decode_raw(ext_buf, sizeof(ext_buf), &decoded));
    TEST_ASSERT_EQ_U32(decoded.struct_size, 160u);
    TEST_ASSERT_EQ_U32(decoded.fw_id, info->fw_id);
    TEST_ASSERT(FW_INFO_HAS_FIELD(&decoded, build_time));
    /* Reject if wire_size exceeds available slot capacity (prevents Flash over-read) */
    TEST_ASSERT(!fw_info_decode_raw(ext_buf, 128u, &decoded));

    /* 3. Backward compat: New reader decodes shorter older record (24 B) without dirty tail read */
    (void)memcpy(short_buf, info, sizeof(short_buf));
    {
        uint16_t old_size = 24u;
        (void)memcpy(&short_buf[6], &old_size, sizeof(old_size));
    }
    TEST_ASSERT(fw_info_decode_raw(short_buf, sizeof(short_buf), &decoded));
    TEST_ASSERT_EQ_U32(decoded.struct_size, 24u);
    TEST_ASSERT(FW_INFO_HAS_FIELD(&decoded, image_origin));
    TEST_ASSERT(!FW_INFO_HAS_FIELD(&decoded, target));
    TEST_ASSERT_EQ_U32((uint32_t)(uint8_t)decoded.target[0], 0u);

    /* 4. Negative checks: wrong magic, wrong abi_major, unaligned/too-short size */
    ext_buf[0] ^= 0xFFu;
    TEST_ASSERT(!fw_info_decode_raw(ext_buf, sizeof(ext_buf), &decoded));

    (void)memcpy(ext_buf, info, sizeof(*info));
    {
        uint16_t bad_major = 2u;
        (void)memcpy(&ext_buf[4], &bad_major, sizeof(bad_major));
    }
    TEST_ASSERT(!fw_info_decode_raw(ext_buf, sizeof(ext_buf), &decoded));

    (void)memcpy(ext_buf, info, sizeof(*info));
    {
        uint16_t bad_size = 126u;
        (void)memcpy(&ext_buf[6], &bad_size, sizeof(bad_size));
    }
    TEST_ASSERT(!fw_info_decode_raw(ext_buf, sizeof(ext_buf), &decoded));
}

static void test_boot_handoff_abi(void)
{
    /* Frozen V1.0 Golden Bytes (52 bytes, little-endian, CRC32 = 0xFBF42186) */
    static const uint8_t golden_v1[BOOT_HANDOFF_V1_SIZE] = {
        0x54u, 0x4Fu, 0x42u, 0x4Bu, 0xABu, 0xB0u, 0xBDu, 0xB4u, 0x01u, 0x00u, 0x34u, 0x00u, 0x01u,
        0x00u, 0x00u, 0x00u, 0x86u, 0x21u, 0xF4u, 0xFBu, 0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x08u, 0x0Bu, 0x00u, 0x00u, 0x00u, 0x01u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x02u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x01u, 0x00u, 0x00u, 0x00u, 0x78u, 0x56u, 0x34u, 0x12u,
    };
    boot_handoff_t pkt;
    boot_handoff_t decoded;
    uint8_t oversized[64];
    uint8_t short_buf[32];
    uint8_t noise[BOOT_HANDOFF_MAX_SIZE];
    uint16_t wire_size = 0u;
    uint32_t crc = 0u;
    boot_token_t tok = {
        .target_fw_id = 3u,
        .mode = (uint8_t)BOOT_TOKEN_MODE_STANDBY_FAST,
        .attempts = 2u,
        .flags = BOOT_TOKEN_FLAG_CONFIRMED,
    };
    boot_token_t tok_out = {0u, 0u, 0u, 0u};
    uint32_t raw_tok = 0u;

    /* 1. Golden V1.0 wire bytes decode identically */
    TEST_ASSERT(boot_handoff_validate_raw(golden_v1, sizeof(golden_v1), &wire_size));
    TEST_ASSERT(wire_size == BOOT_HANDOFF_V1_SIZE);
    TEST_ASSERT(boot_handoff_decode_raw(golden_v1, sizeof(golden_v1), &decoded));
    TEST_ASSERT(decoded.flags == BOOT_HANDOFF_FLAG_HANDED_OFF);
    TEST_ASSERT(decoded.reset_cause == BOOT_RESET_POR);
    TEST_ASSERT(decoded.reset_raw == 0x08000000u);
    TEST_ASSERT(decoded.boot_caps == 0x0000000Bu);
    TEST_ASSERT(decoded.boot_ver_major == 1u);
    TEST_ASSERT(decoded.active_fw_id == FW_ID_APP);
    TEST_ASSERT(decoded.boot_attempts == 1u);
    TEST_ASSERT(decoded.cmd_arg == 0x12345678u);
    TEST_ASSERT(BOOT_HANDOFF_HAS_FIELD(&decoded, cmd_arg));

    /* 2. Re-sealing the same fields reproduces the exact golden wire bytes */
    boot_handoff_init(&pkt);
    pkt.flags = BOOT_HANDOFF_FLAG_HANDED_OFF;
    pkt.reset_cause = BOOT_RESET_POR;
    pkt.reset_raw = 0x08000000u;
    pkt.boot_caps = 0x0000000Bu;
    pkt.boot_ver_major = 1u;
    pkt.active_fw_id = FW_ID_APP;
    pkt.boot_attempts = 1u;
    pkt.cmd_arg = 0x12345678u;
    boot_handoff_seal(&pkt);
    TEST_ASSERT(memcmp(&pkt, golden_v1, sizeof(golden_v1)) == 0);

    /* 3. Forward compatibility: Old Boot (52 B) reads New App (64 B appended fields) */
    (void)memset(oversized, 0x5Au, sizeof(oversized));
    (void)memcpy(oversized, golden_v1, sizeof(golden_v1));
    {
        uint16_t ext_size = 64u;
        (void)memcpy(&oversized[10], &ext_size, sizeof(ext_size));
        crc = boot_handoff_crc32_raw(oversized, ext_size);
        (void)memcpy(&oversized[16], &crc, sizeof(crc));
    }
    TEST_ASSERT(boot_handoff_decode_raw(oversized, sizeof(oversized), &decoded));
    TEST_ASSERT(decoded.struct_size == 64u);
    TEST_ASSERT(decoded.cmd_arg == 0x12345678u);
    TEST_ASSERT(BOOT_HANDOFF_HAS_FIELD(&decoded, cmd_arg));

    /* 4. Backward compatibility: New reader handles shorter older packet (32 B) */
    (void)memcpy(short_buf, golden_v1, sizeof(short_buf));
    {
        uint16_t old_size = 32u;
        (void)memcpy(&short_buf[10], &old_size, sizeof(old_size));
        crc = boot_handoff_crc32_raw(short_buf, old_size);
        (void)memcpy(&short_buf[16], &crc, sizeof(crc));
    }
    TEST_ASSERT(boot_handoff_decode_raw(short_buf, sizeof(short_buf), &decoded));
    TEST_ASSERT(decoded.struct_size == 32u);
    TEST_ASSERT(BOOT_HANDOFF_HAS_FIELD(&decoded, boot_caps));
    TEST_ASSERT(!BOOT_HANDOFF_HAS_FIELD(&decoded, cmd_arg));
    TEST_ASSERT(decoded.cmd_arg == 0u);

    /* 5. Negative tests: bit flip, wrong abi_major, cold-boot 0xA5 noise */
    oversized[24] ^= 0x01u;
    TEST_ASSERT(!boot_handoff_validate_raw(oversized, sizeof(oversized), NULL));

    (void)memcpy(oversized, golden_v1, sizeof(golden_v1));
    {
        uint16_t bad_major = 2u;
        (void)memcpy(&oversized[8], &bad_major, sizeof(bad_major));
        crc = boot_handoff_crc32_raw(oversized, BOOT_HANDOFF_V1_SIZE);
        (void)memcpy(&oversized[16], &crc, sizeof(crc));
    }
    TEST_ASSERT(!boot_handoff_validate_raw(oversized, BOOT_HANDOFF_V1_SIZE, NULL));

    (void)memset(noise, 0xA5, sizeof(noise));
    TEST_ASSERT(!boot_handoff_validate_raw(noise, sizeof(noise), NULL));

    /* 6. Tier-1 Backup Token encode/decode and corruption rejection */
    raw_tok = boot_token_encode(&tok);
    TEST_ASSERT(boot_token_decode(raw_tok, ~raw_tok, &tok_out));
    TEST_ASSERT(tok_out.target_fw_id == 3u);
    TEST_ASSERT(tok_out.mode == (uint8_t)BOOT_TOKEN_MODE_STANDBY_FAST);
    TEST_ASSERT(tok_out.attempts == 2u);
    TEST_ASSERT(tok_out.flags == BOOT_TOKEN_FLAG_CONFIRMED);
    TEST_ASSERT(!boot_token_decode(raw_tok, ~raw_tok ^ 1u, &tok_out));
    TEST_ASSERT(!boot_token_decode(0u, ~0u, &tok_out));

    /* 7. Normalized reset cause string mapping & priority */
    TEST_ASSERT(strcmp(boot_reset_cause_str(BOOT_RESET_STANDBY | BOOT_RESET_POR), "STANDBY") == 0);
    TEST_ASSERT(strcmp(boot_reset_cause_str(BOOT_RESET_WDT), "WDT") == 0);
    TEST_ASSERT(strcmp(boot_reset_cause_str(BOOT_RESET_WWDT), "WWDT") == 0);
    TEST_ASSERT(strcmp(boot_reset_cause_str(BOOT_RESET_SW), "SW") == 0);
    TEST_ASSERT(strcmp(boot_reset_cause_str(BOOT_RESET_POR), "POR") == 0);
    TEST_ASSERT(strcmp(boot_reset_cause_str(BOOT_RESET_PIN), "NRST") == 0);
    TEST_ASSERT(strcmp(boot_reset_cause_str(BOOT_RESET_LOW_PWR), "LOW_PWR") == 0);
    TEST_ASSERT(strcmp(boot_reset_cause_str(BOOT_RESET_NONE), "UNKNOWN") == 0);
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
    LOG_W("t", "z=%zu ll=%lld s=%.4s %-5s tail=%d", (size_t)1234u, -9876543210LL, "abcdef", "hi",
          77);
    TEST_ASSERT(cap.calls == 1u);
    TEST_ASSERT(strstr(cap.buf, "[    42][W][t] z=1234 ll=-9876543210 s=abcd hi    tail=77\r\n") !=
                NULL);

    {
        const char *volatile null_str = NULL;
        memset(&cap, 0, sizeof(cap));
        LOG_E("t", "min=%d null=%s hex=0x%08lx %%", INT_MIN, null_str, 0x12ABul);
        TEST_ASSERT(cap.calls == 1u);
        TEST_ASSERT(strstr(cap.buf, "min=-2147483648 null=(null) hex=0x000012ab %\r\n") != NULL);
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
    TEST_ASSERT((cap.calls == 1u) && (lock_st.lock_calls == 1u) && (lock_st.unlock_calls == 1u));

    lock_st.allow = false;
    LOG_E("lk", "dropped");
    TEST_ASSERT((cap.calls == 1u) && (lock_st.lock_calls == 2u) && (lock_st.unlock_calls == 1u));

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

    TEST_ASSERT(ringbuf_init(NULL, storage, sizeof(storage)) == KEEL_ERR_INVALID_ARG);
    TEST_ASSERT(ringbuf_init(&rb, NULL, sizeof(storage)) == KEEL_ERR_INVALID_ARG);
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
    TEST_ASSERT((rptr[0] == 4u) && (rptr[1] == 5u) && (rptr[2] == 0xAAu) && (rptr[4] == 0xCCu));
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

    /* Verify CORE_IGNORE_RESULT cleanly suppresses CORE_NODISCARD warnings */
    CORE_IGNORE_RESULT(drv_led_toggle(&led_lo));
    TEST_ASSERT(!hw_lo.level_high);
    TEST_ASSERT(led_lo.is_on);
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

    TEST_ASSERT(kv_get_bytes(&kv, "blob", raw_out, 2u, &raw_len) == KEEL_ERR_BUFFER_TOO_SMALL);
    TEST_ASSERT(kv_get_u32(&kv, "blob", &u32_val) == KEEL_ERR_STATE);
    TEST_ASSERT(kv_add_u32(&kv, "blob", 1u, &u32_val) == KEEL_ERR_STATE);
    TEST_ASSERT(kv_get_bytes(&kv, "blob", raw_out, sizeof(raw_out), &raw_len) == KEEL_OK);
    TEST_ASSERT((raw_len == sizeof(raw_in)) && (raw_out[0] == 0x11u) && (raw_out[2] == 0x33u));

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
    TEST_ASSERT(ringbuf_init(&g_conc_rb, g_conc_rb_storage, sizeof(g_conc_rb_storage)) == KEEL_OK);

    osal_delay_ms(5u);
    g_pre_sched_tick_ms = osal_get_tick_ms();
    TEST_ASSERT(g_pre_sched_tick_ms >= 5u);

    TEST_ASSERT(xTaskCreateStatic(test_conc_worker, "w1", TEST_CONC_STACK_WORDS, NULL, 1u,
                                  g_conc_stack1, &g_conc_t1) != NULL);
    TEST_ASSERT(xTaskCreateStatic(test_conc_worker, "w2", TEST_CONC_STACK_WORDS, NULL, 1u,
                                  g_conc_stack2, &g_conc_t2) != NULL);
    TEST_ASSERT(xTaskCreateStatic(test_conc_rb_producer, "rbp", TEST_CONC_STACK_WORDS, NULL, 1u,
                                  g_conc_stack_rb_prod, &g_conc_rb_prod) != NULL);
    TEST_ASSERT(xTaskCreateStatic(test_conc_rb_consumer, "rbc", TEST_CONC_STACK_WORDS, NULL, 1u,
                                  g_conc_stack_rb_cons, &g_conc_rb_cons) != NULL);
    TEST_ASSERT(xTaskCreateStatic(test_conc_coordinator, "coord", TEST_CONC_STACK_WORDS, NULL, 2u,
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
    test_crc32();
    test_fw_info();
    test_boot_handoff_abi();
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
