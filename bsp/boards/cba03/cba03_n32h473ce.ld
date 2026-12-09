/* N32H473CE Linker Script for CBA03 (512 KB Flash, 144 KB SRAM).
 * Uses generated keel_memory_regions.ld (SSOT from memory_map.cmake) and the
 * shared opt-in keel_cortex_m_sections.ld template.
 */

ENTRY(Reset_Handler)

INCLUDE keel_memory_regions.ld
INCLUDE keel_cortex_m_sections.ld
