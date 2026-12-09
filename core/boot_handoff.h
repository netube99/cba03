#ifndef CORE_BOOT_HANDOFF_H
#define CORE_BOOT_HANDOFF_H

#include "core/types.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define BOOT_HANDOFF_MAGIC 0x4B424F54u /* "KBOT" */
#define BOOT_HANDOFF_ABI_MAJOR 1u
#define BOOT_HANDOFF_HDR_SIZE 20u
#define BOOT_HANDOFF_V1_SIZE 52u
#define BOOT_HANDOFF_MAX_SIZE 128u

/* Header flags */
#define BOOT_HANDOFF_FLAG_HANDED_OFF (1u << 0u)

/* Normalized hardware reset / wakeup causes */
#define BOOT_RESET_NONE 0u
#define BOOT_RESET_POR (1u << 0u)
#define BOOT_RESET_PIN (1u << 1u)
#define BOOT_RESET_SW (1u << 2u)
#define BOOT_RESET_WDT (1u << 3u)
#define BOOT_RESET_WWDT (1u << 4u)
#define BOOT_RESET_LOW_PWR (1u << 5u)
#define BOOT_RESET_STANDBY (1u << 6u)

/* Runtime Bootloader capability bits (auto-derived from Boot command/feature table) */
#define BOOT_CAP_MULTI_SLOT (1u << 0u)
#define BOOT_CAP_FAST_WAKEUP (1u << 1u)
#define BOOT_CAP_DFU (1u << 2u)
#define BOOT_CAP_ROLLBACK (1u << 3u)

/* App <-> Boot one-shot request commands */
typedef enum
{
    BOOT_CMD_NONE = 0u,
    BOOT_CMD_BOOT_TARGET = 1u,
    BOOT_CMD_DFU = 2u,
    BOOT_CMD_RECOVERY = 3u,
} boot_cmd_t;

/* Tier-1 persistent backup token (8 bytes: token + ~token, survives Standby) */
#define BOOT_TOKEN_MAGIC 0xB007u

typedef enum
{
    BOOT_TOKEN_MODE_NORMAL = 0u,
    BOOT_TOKEN_MODE_STANDBY_FAST = 1u,
    BOOT_TOKEN_MODE_DFU = 2u,
    BOOT_TOKEN_MODE_BOOT_TARGET = 3u,
} boot_token_mode_t;

#define BOOT_TOKEN_FLAG_CONFIRMED (1u << 0u)

typedef struct
{
    uint8_t target_fw_id; /* 4-bit: 0..15 */
    uint8_t mode;         /* 4-bit: boot_token_mode_t */
    uint8_t attempts;     /* 4-bit: 0..15 */
    uint8_t flags;        /* 4-bit: BOOT_TOKEN_FLAG_* */
} boot_token_t;

/**
 * @brief Check whether a decoded handoff packet from a peer contains @p field.
 *
 * Uses compiler-populated struct_size rather than a manually maintained minor version.
 */
#define BOOT_HANDOFF_HAS_FIELD(pkt, field) \
    ((pkt)->struct_size >= (uint16_t)(offsetof(boot_handoff_t, field) + sizeof((pkt)->field)))

/**
 * @brief Cross-reset Boot <-> App handoff packet placed in fixed top-of-SRAM RAM_HANDOFF.
 *
 * Frozen 20-byte header with crc32 at fixed offset 16 covering [0..15] + [20..struct_size).
 * Future fields may ONLY be appended at the end; existing field offsets are immutable.
 */
typedef struct
{
    /* Frozen 20-byte header */
    uint32_t magic;
    uint32_t magic_inv;
    uint16_t abi_major;
    uint16_t struct_size;
    uint16_t flags;
    uint16_t hdr_reserved;
    uint32_t crc32;

    /* V1.0 payload (offsets 20..51, total 52 bytes) */
    uint32_t reset_cause;
    uint32_t reset_raw;
    uint32_t boot_caps;
    uint16_t boot_ver_major;
    uint16_t boot_ver_minor;
    uint16_t boot_ver_patch;
    uint16_t active_fw_id;
    uint16_t req_cmd;
    uint16_t req_target_id;
    uint16_t boot_attempts;
    uint16_t reserved;
    uint32_t cmd_arg;
} boot_handoff_t;

/**
 * @brief Zero-initialize @p pkt and populate immutable header defaults.
 */
void boot_handoff_init(boot_handoff_t *pkt);

/**
 * @brief Stamp magic, abi_major, sizeof(*pkt), and prefix-skipping CRC32 into @p pkt.
 */
void boot_handoff_seal(boot_handoff_t *pkt);

/**
 * @brief Validate a raw byte buffer against the frozen header and CRC32 over [0..15]+[20..size).
 * @param buf           Pointer to raw retained RAM buffer.
 * @param buf_cap       Maximum readable capacity in bytes (capped by BOOT_HANDOFF_MAX_SIZE).
 * @param out_wire_size Optional output receiving the validated wire struct_size.
 * @return true if valid and compatible with BOOT_HANDOFF_ABI_MAJOR.
 */
bool boot_handoff_validate_raw(const uint8_t *buf, size_t buf_cap, uint16_t *out_wire_size);

/**
 * @brief Validate and decode a raw buffer into @p out_pkt with forward/backward size handling.
 *
 * - Newer peer (wire_size > sizeof(*out_pkt)): CRC validates all wire_size bytes; trailing
 *   unknown bytes are safely ignored; out_pkt->struct_size preserves the peer wire_size.
 * - Older peer (wire_size < sizeof(*out_pkt)): missing trailing fields default to 0;
 *   out_pkt->struct_size preserves the peer wire_size so BOOT_HANDOFF_HAS_FIELD() is exact.
 */
bool boot_handoff_decode_raw(const uint8_t *buf, size_t buf_cap, boot_handoff_t *out_pkt);

/**
 * @brief Compute raw 32-bit CRC32 used by boot_handoff packets (IEEE 802.3 polynomial).
 */
uint32_t boot_handoff_crc32_raw(const uint8_t *buf, uint16_t wire_size);

/**
 * @brief Pack a Tier-1 persistent backup token into a 32-bit word (pair with ~raw).
 */
uint32_t boot_token_encode(const boot_token_t *tok);

/**
 * @brief Validate and unpack a Tier-1 backup token word pair (raw, raw_inv).
 */
bool boot_token_decode(uint32_t raw, uint32_t raw_inv, boot_token_t *out_tok);

/**
 * @brief Convert a normalized BOOT_RESET_* bitmask into a static label.
 * @note  Returns the highest-priority cause (STANDBY > WDT > WWDT > SW > POR > NRST > LOW_PWR),
 *        or "UNKNOWN" if no standard bit is set.
 */
const char *boot_reset_cause_str(uint32_t reset_cause);

#ifdef __cplusplus
}
#endif

#endif /* CORE_BOOT_HANDOFF_H */
