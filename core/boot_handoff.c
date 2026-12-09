#include "core/boot_handoff.h"
#include "core/crc32.h"

#include <string.h>

CORE_STATIC_ASSERT(sizeof(boot_handoff_t) == BOOT_HANDOFF_V1_SIZE,
                   "boot_handoff_t size changed; update assertions and golden tests");
CORE_STATIC_ASSERT(sizeof(boot_handoff_t) <= BOOT_HANDOFF_MAX_SIZE,
                   "boot_handoff_t exceeds BOOT_HANDOFF_MAX_SIZE");
CORE_STATIC_ASSERT((sizeof(boot_handoff_t) % 4u) == 0u,
                   "boot_handoff_t size must remain 4-byte aligned");

/* Frozen 20-byte header offsets */
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, magic) == 0u, "magic offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, magic_inv) == 4u, "magic_inv offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, abi_major) == 8u, "abi_major offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, struct_size) == 10u, "struct_size offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, flags) == 12u, "flags offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, hdr_reserved) == 14u, "hdr_reserved offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, crc32) == 16u, "crc32 offset drifted");

/* Frozen V1.0 payload offsets */
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, reset_cause) == 20u, "reset_cause offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, reset_raw) == 24u, "reset_raw offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, boot_caps) == 28u, "boot_caps offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, boot_ver_major) == 32u,
                   "boot_ver_major offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, boot_ver_minor) == 34u,
                   "boot_ver_minor offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, boot_ver_patch) == 36u,
                   "boot_ver_patch offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, active_fw_id) == 38u, "active_fw_id offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, req_cmd) == 40u, "req_cmd offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, req_target_id) == 42u, "req_target_id offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, boot_attempts) == 44u, "boot_attempts offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, reserved) == 46u, "reserved offset drifted");
CORE_STATIC_ASSERT(offsetof(boot_handoff_t, cmd_arg) == 48u, "cmd_arg offset drifted");

uint32_t boot_handoff_crc32_raw(const uint8_t *buf, uint16_t wire_size)
{
    uint32_t crc = core_crc32_init();

    if ((buf == NULL) || (wire_size < BOOT_HANDOFF_HDR_SIZE))
    {
        return 0u;
    }

    /* Hash bytes [0..15] (header before crc32) and [20..wire_size) (payload) */
    crc = core_crc32_update(crc, buf, 16u);
    if (wire_size > BOOT_HANDOFF_HDR_SIZE)
    {
        crc = core_crc32_update(crc, &buf[BOOT_HANDOFF_HDR_SIZE],
                                (size_t)(wire_size - BOOT_HANDOFF_HDR_SIZE));
    }
    return core_crc32_final(crc);
}

void boot_handoff_init(boot_handoff_t *pkt)
{
    if (pkt == NULL)
    {
        return;
    }

    (void)memset(pkt, 0, sizeof(*pkt));
    pkt->magic = BOOT_HANDOFF_MAGIC;
    pkt->magic_inv = ~BOOT_HANDOFF_MAGIC;
    pkt->abi_major = BOOT_HANDOFF_ABI_MAJOR;
    pkt->struct_size = (uint16_t)sizeof(*pkt);
}

void boot_handoff_seal(boot_handoff_t *pkt)
{
    if (pkt == NULL)
    {
        return;
    }

    pkt->magic = BOOT_HANDOFF_MAGIC;
    pkt->magic_inv = ~BOOT_HANDOFF_MAGIC;
    pkt->abi_major = BOOT_HANDOFF_ABI_MAJOR;
    pkt->struct_size = (uint16_t)sizeof(*pkt);
    pkt->hdr_reserved = 0u;
    pkt->crc32 = boot_handoff_crc32_raw((const uint8_t *)pkt, pkt->struct_size);
}

bool boot_handoff_validate_raw(const uint8_t *buf, size_t buf_cap, uint16_t *out_wire_size)
{
    uint32_t magic = 0u;
    uint32_t magic_inv = 0u;
    uint16_t abi_major = 0u;
    uint16_t wire_size = 0u;
    uint32_t stored_crc = 0u;
    uint32_t calc_crc = 0u;
    size_t max_cap = buf_cap;

    if ((buf == NULL) || (buf_cap < BOOT_HANDOFF_HDR_SIZE))
    {
        return false;
    }
    if (max_cap > BOOT_HANDOFF_MAX_SIZE)
    {
        max_cap = BOOT_HANDOFF_MAX_SIZE;
    }

    (void)memcpy(&magic, &buf[0], sizeof(magic));
    (void)memcpy(&magic_inv, &buf[4], sizeof(magic_inv));
    (void)memcpy(&abi_major, &buf[8], sizeof(abi_major));
    (void)memcpy(&wire_size, &buf[10], sizeof(wire_size));
    (void)memcpy(&stored_crc, &buf[16], sizeof(stored_crc));

    if ((magic != BOOT_HANDOFF_MAGIC) || (magic_inv != ~BOOT_HANDOFF_MAGIC))
    {
        return false;
    }
    if (abi_major != BOOT_HANDOFF_ABI_MAJOR)
    {
        return false;
    }
    if ((wire_size < BOOT_HANDOFF_HDR_SIZE) || ((size_t)wire_size > max_cap) ||
        ((wire_size % 4u) != 0u))
    {
        return false;
    }

    calc_crc = boot_handoff_crc32_raw(buf, wire_size);
    if (calc_crc != stored_crc)
    {
        return false;
    }

    if (out_wire_size != NULL)
    {
        *out_wire_size = wire_size;
    }
    return true;
}

bool boot_handoff_decode_raw(const uint8_t *buf, size_t buf_cap, boot_handoff_t *out_pkt)
{
    uint16_t wire_size = 0u;
    size_t copy_len = 0u;

    if (out_pkt == NULL)
    {
        return false;
    }
    if (!boot_handoff_validate_raw(buf, buf_cap, &wire_size))
    {
        return false;
    }

    (void)memset(out_pkt, 0, sizeof(*out_pkt));
    copy_len = ((size_t)wire_size < sizeof(*out_pkt)) ? (size_t)wire_size : sizeof(*out_pkt);
    (void)memcpy(out_pkt, buf, copy_len);
    out_pkt->struct_size = wire_size;
    return true;
}

uint32_t boot_token_encode(const boot_token_t *tok)
{
    uint32_t word = ((uint32_t)BOOT_TOKEN_MAGIC) << 16u;

    if (tok == NULL)
    {
        return word;
    }

    word |= ((uint32_t)(tok->target_fw_id & 0x0Fu)) << 12u;
    word |= ((uint32_t)(tok->mode & 0x0Fu)) << 8u;
    word |= ((uint32_t)(tok->attempts & 0x0Fu)) << 4u;
    word |= (uint32_t)(tok->flags & 0x0Fu);
    return word;
}

bool boot_token_decode(uint32_t raw, uint32_t raw_inv, boot_token_t *out_tok)
{
    if ((raw_inv != ~raw) || (((raw >> 16u) & 0xFFFFu) != BOOT_TOKEN_MAGIC))
    {
        return false;
    }

    if (out_tok != NULL)
    {
        out_tok->target_fw_id = (uint8_t)((raw >> 12u) & 0x0Fu);
        out_tok->mode = (uint8_t)((raw >> 8u) & 0x0Fu);
        out_tok->attempts = (uint8_t)((raw >> 4u) & 0x0Fu);
        out_tok->flags = (uint8_t)(raw & 0x0Fu);
    }
    return true;
}

const char *boot_reset_cause_str(uint32_t reset_cause)
{
    if ((reset_cause & BOOT_RESET_STANDBY) != 0u)
    {
        return "STANDBY";
    }
    if ((reset_cause & BOOT_RESET_WDT) != 0u)
    {
        return "WDT";
    }
    if ((reset_cause & BOOT_RESET_WWDT) != 0u)
    {
        return "WWDT";
    }
    if ((reset_cause & BOOT_RESET_SW) != 0u)
    {
        return "SW";
    }
    if ((reset_cause & BOOT_RESET_POR) != 0u)
    {
        return "POR";
    }
    if ((reset_cause & BOOT_RESET_PIN) != 0u)
    {
        return "NRST";
    }
    if ((reset_cause & BOOT_RESET_LOW_PWR) != 0u)
    {
        return "LOW_PWR";
    }
    return "UNKNOWN";
}
