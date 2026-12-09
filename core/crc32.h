#ifndef CORE_CRC32_H
#define CORE_CRC32_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C"
{
#endif

/**
 * @brief Return the initial accumulator for streaming IEEE 802.3 CRC-32.
 * @note  Pure stateless bitwise implementation: zero .rodata lookup table,
 *        zero locks/assertions; safe inside HardFault/NMI handlers.
 */
uint32_t core_crc32_init(void);

/**
 * @brief Feed @p len bytes into a running IEEE 802.3 CRC-32 accumulator.
 */
uint32_t core_crc32_update(uint32_t crc, const uint8_t *data, size_t len);

/**
 * @brief Finalize a streaming IEEE 802.3 CRC-32 accumulator.
 */
uint32_t core_crc32_final(uint32_t crc);

/**
 * @brief Compute one-shot IEEE 802.3 CRC-32 over @p data[0..len).
 */
uint32_t core_crc32(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* CORE_CRC32_H */
