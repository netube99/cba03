#include "bsp/bsp.h"
#include "bsp/bsp_boot.h"
#include "core/assert.h"
#include "core/boot_handoff.h"
#include "core/crc32.h"
#include "core/entry.h"
#include "core/err.h"
#include "core/fw_info.h"
#include "core/log.h"
#include "core/osal.h"
#include "core/ringbuf.h"
#include "core/types.h"
#include "drivers/led.h"
#include "middleware/kv.h"

#include <cstdint>
#include <cstring>

int main()
{
    uint8_t storage[8] = {0};
    ringbuf_t rb{};
    if (ringbuf_init(&rb, storage, sizeof(storage)) != KEEL_OK)
    {
        return 1;
    }

    const uint8_t payload[3] = {1u, 2u, 3u};
    if (ringbuf_write(&rb, payload, sizeof(payload)) != sizeof(payload))
    {
        return 2;
    }

    uint8_t out[3] = {0};
    if (ringbuf_read(&rb, out, sizeof(out)) != sizeof(out))
    {
        return 3;
    }

    const fw_info_t *info = fw_info_get();
    fw_info_t decoded_info{};
    if ((info == nullptr) || (info->magic != FW_INFO_MAGIC) ||
        !fw_info_decode_raw(reinterpret_cast<const uint8_t *>(info), sizeof(*info), &decoded_info))
    {
        return 4;
    }

    boot_handoff_t handoff{};
    boot_handoff_init(&handoff);
    boot_handoff_seal(&handoff);
    if (!boot_handoff_validate_raw(reinterpret_cast<const uint8_t *>(&handoff), sizeof(handoff),
                                   nullptr) ||
        (boot_reset_cause_str(BOOT_RESET_POR) == nullptr) ||
        (core_crc32(payload, sizeof(payload)) == 0u))
    {
        return 5;
    }

    CORE_IGNORE_RESULT(ringbuf_init(&rb, storage, sizeof(storage)));

    return (std::memcmp(payload, out, sizeof(payload)) == 0) ? 0 : 6;
}
