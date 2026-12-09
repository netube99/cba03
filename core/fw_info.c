#include "core/fw_info.h"
#include "core/types.h"
#include "fw_meta_gen.h"

#include <string.h>

CORE_STATIC_ASSERT(sizeof(fw_info_t) == FW_INFO_V1_SIZE,
                   "fw_info_t size must remain 128 bytes with zero padding");
CORE_STATIC_ASSERT((sizeof(fw_info_t) % 4u) == 0u, "fw_info_t size must remain 4-byte aligned");

/* Frozen 8-byte header offsets */
CORE_STATIC_ASSERT(offsetof(fw_info_t, magic) == 0u, "fw_info_t.magic offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, abi_major) == 4u, "fw_info_t.abi_major offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, struct_size) == 6u, "fw_info_t.struct_size offset drifted");

/* Frozen V1.0 payload offsets */
CORE_STATIC_ASSERT(offsetof(fw_info_t, fw_id) == 8u, "fw_info_t.fw_id offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, flags) == 10u, "fw_info_t.flags offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, image_origin) == 12u,
                   "fw_info_t.image_origin offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, ver_major) == 16u, "fw_info_t.ver_major offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, ver_minor) == 18u, "fw_info_t.ver_minor offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, ver_patch) == 20u, "fw_info_t.ver_patch offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, git_dirty) == 22u, "fw_info_t.git_dirty offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, reserved) == 23u, "fw_info_t.reserved offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, target) == 24u, "fw_info_t.target offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, board) == 40u, "fw_info_t.board offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, board_rev) == 64u, "fw_info_t.board_rev offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, git_hash) == 76u, "fw_info_t.git_hash offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, build_type) == 88u, "fw_info_t.build_type offset drifted");
CORE_STATIC_ASSERT(offsetof(fw_info_t, build_time) == 104u, "fw_info_t.build_time offset drifted");

#if defined(__APPLE__)
#define FW_INFO_ATTR CORE_USED CORE_SECTION("__DATA,fw_info")
#else
#define FW_INFO_ATTR CORE_USED CORE_SECTION(".fw_info")
#endif

static const fw_info_t g_fw_info FW_INFO_ATTR = {
    .magic = FW_INFO_MAGIC,
    .abi_major = FW_INFO_ABI_MAJOR,
    .struct_size = (uint16_t)sizeof(fw_info_t),
    .fw_id = FW_META_FW_ID,
    .flags = 0u,
    .image_origin = FW_META_IMAGE_ORIGIN,
    .ver_major = FW_META_VER_MAJOR,
    .ver_minor = FW_META_VER_MINOR,
    .ver_patch = FW_META_VER_PATCH,
    .git_dirty = FW_META_GIT_DIRTY,
    .reserved = 0u,
    .target = FW_META_TARGET,
    .board = FW_META_BOARD,
    .board_rev = FW_META_BOARD_REV,
    .git_hash = FW_META_GIT_HASH,
    .build_type = FW_META_BUILD_TYPE,
    .build_time = FW_META_BUILD_TIME,
};

const fw_info_t *fw_info_get(void)
{
    return &g_fw_info;
}

bool fw_info_decode_raw(const uint8_t *buf, size_t buf_cap, fw_info_t *out_info)
{
    uint32_t magic = 0u;
    uint16_t abi_major = 0u;
    uint16_t wire_size = 0u;
    size_t copy_len = 0u;

    if ((buf == NULL) || (out_info == NULL) || (buf_cap < FW_INFO_MIN_SIZE))
    {
        return false;
    }

    (void)memcpy(&magic, &buf[0], sizeof(magic));
    (void)memcpy(&abi_major, &buf[4], sizeof(abi_major));
    (void)memcpy(&wire_size, &buf[6], sizeof(wire_size));

    if ((magic != FW_INFO_MAGIC) || (abi_major != FW_INFO_ABI_MAJOR))
    {
        return false;
    }
    if ((wire_size < FW_INFO_MIN_SIZE) || ((size_t)wire_size > buf_cap) || ((wire_size % 4u) != 0u))
    {
        return false;
    }

    (void)memset(out_info, 0, sizeof(*out_info));
    copy_len = ((size_t)wire_size < sizeof(*out_info)) ? (size_t)wire_size : sizeof(*out_info);
    (void)memcpy(out_info, buf, copy_len);
    out_info->struct_size = wire_size;
    return true;
}
