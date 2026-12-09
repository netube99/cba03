/* Linker script for AT32L021C8T7 (64KB Flash, 9KB SRAM)
 * Uses generated keel_memory_regions.ld (SSOT from memory_map.cmake) and the
 * shared opt-in keel_cortex_m_sections.ld template for unified single-firmware
 * (standalone) and multi-firmware (boot/app) builds.
 */

ENTRY(Reset_Handler)

INCLUDE keel_memory_regions.ld
INCLUDE keel_cortex_m_sections.ld
