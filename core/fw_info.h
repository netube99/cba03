#ifndef CORE_FW_INFO_H
#define CORE_FW_INFO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FW_INFO_MAGIC 0x4B45454Cu /* "KEEL" */
#define FW_INFO_ABI_MAJOR 1u
#define FW_INFO_HDR_SIZE 8u
#define FW_INFO_MIN_SIZE 16u
#define FW_INFO_V1_SIZE 128u

/* Well-known firmware role IDs (products may define additional IDs >= 4u) */
#define FW_ID_BOOT 1u
#define FW_ID_APP 2u

/**
 * @brief Check whether a decoded fw_info_t record from a peer contains @p field.
 *
 * Uses compiler-populated struct_size rather than a manually maintained minor version.
 */
#define FW_INFO_HAS_FIELD(info, field) \
    ((info)->struct_size >= (uint16_t)(offsetof(fw_info_t, field) + sizeof((info)->field)))

/**
 * @brief Build-time read-only firmware metadata linked into the .fw_info section.
 *
 * Frozen 8-byte header (magic, abi_major, struct_size), explicitly 4-byte aligned
 * with zero implicit padding (128 bytes). Future fields may ONLY be appended at the
 * end; existing field offsets are immutable.
 */
typedef struct
{
    /* Frozen 8-byte header */
    uint32_t magic;
    uint16_t abi_major;
    uint16_t struct_size;

    /* V1.0 payload (offsets 8..127, total 128 bytes) */
    uint16_t fw_id;
    uint16_t flags;
    uint32_t image_origin;
    uint16_t ver_major;
    uint16_t ver_minor;
    uint16_t ver_patch;
    uint8_t git_dirty;
    uint8_t reserved;
    char target[16];
    char board[24];
    char board_rev[12];
    char git_hash[12];
    char build_type[16];
    char build_time[24];
} fw_info_t;

/**
 * @brief Return a pointer to the immutable firmware metadata record.
 */
const fw_info_t *fw_info_get(void);

/**
 * @brief Validate and decode a raw .fw_info buffer with forward/backward size handling.
 *
 * - Newer peer (wire_size > sizeof(*out_info)): trailing unknown bytes are ignored;
 *   out_info->struct_size preserves wire_size.
 * - Older peer (wire_size < sizeof(*out_info)): missing trailing fields default to 0;
 *   out_info->struct_size preserves wire_size so FW_INFO_HAS_FIELD() is exact.
 *
 * @param buf      Pointer to raw .fw_info bytes in Flash or RAM.
 * @param buf_cap  Maximum readable bytes available from @p buf (e.g. slot_size - offset).
 * @param out_info Destination decoded record (must be non-NULL).
 * @return true if magic, abi_major, alignment, and bounds are valid.
 */
bool fw_info_decode_raw(const uint8_t *buf, size_t buf_cap, fw_info_t *out_info);

#ifdef __cplusplus
}
#endif

#endif /* CORE_FW_INFO_H */
