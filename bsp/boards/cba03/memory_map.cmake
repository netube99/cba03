# Single-source-of-truth Flash/RAM layout for CBA03 (N32H473CE: 512 KB Flash, 144 KB SRAM)

set(KEEL_PHYS_FLASH_ORIGIN  0x08000000)
set(KEEL_PHYS_FLASH_SIZE    0x00080000) # 512 KB
set(KEEL_FLASH_PAGE_SIZE    0x00000800) # 2 KB erase sector
set(KEEL_VTOR_ALIGN         0x00000400) # 1 KB Cortex-M4 VTOR alignment (139 vectors = 556 B)
set(KEEL_FW_INFO_OFFSET     0x00000400) # Fixed .fw_info offset after 556 B .isr_vector
set(KEEL_PHYS_RAM_ORIGIN    0x20000000)
set(KEEL_PHYS_RAM_SIZE      0x00024000) # 144 KB

# Fixed top-of-SRAM retained regions (32-byte aligned)
set(KEEL_FAULT_RAM_SIZE     0x00000040) # 64 B: always pinned for crash persistence
set(KEEL_HANDOFF_RAM_SIZE   0x00000080) # 128 B in multi-fw (0 B in standalone)
