#ifndef CORE_FW_INFO_H
#define CORE_FW_INFO_H

#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

#define FW_INFO_MAGIC 0x4B45454Cu /* "KEEL" */
#define FW_INFO_STRUCT_VERSION 2u

typedef enum
{
    FW_IMAGE_TYPE_APP = 1u,
    FW_IMAGE_TYPE_BOOT = 2u,
    FW_IMAGE_TYPE_RECOVERY = 3u,
} fw_image_type_t;

/**
 * @brief Build-time read-only firmware metadata linked into the .fw_info section.
 *
 * Explicitly 4-byte aligned with zero implicit padding (132 bytes).
 */
typedef struct
{
    uint32_t magic;
    uint32_t struct_version;
    uint32_t image_type;
    uint16_t ver_major;
    uint16_t ver_minor;
    uint16_t ver_patch;
    uint8_t git_dirty;
    uint8_t reserved;
    char board[32];
    char board_rev[16];
    char git_hash[16];
    char build_type[16];
    char build_time[32];
} fw_info_t;

/**
 * @brief Return a pointer to the immutable firmware metadata record.
 */
const fw_info_t *fw_info_get(void);

#ifdef __cplusplus
}
#endif

#endif /* CORE_FW_INFO_H */
