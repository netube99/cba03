# Single-source-of-truth Flash/RAM layout for AT-START-L021 (AT32L021C8T7: 64 KB Flash, 9 KB SRAM)

set(KEEL_PHYS_FLASH_ORIGIN  0x08000000)
set(KEEL_PHYS_FLASH_SIZE    0x00010000) # 64 KB
set(KEEL_FLASH_PAGE_SIZE    0x00000400) # 1 KB erase sector
set(KEEL_VTOR_ALIGN         0x00000100) # 256 B Cortex-M0+ VTOR alignment
set(KEEL_FW_INFO_OFFSET     0x00000100) # Fixed .fw_info offset after 188 B .isr_vector
set(KEEL_PHYS_RAM_ORIGIN    0x20000000)
set(KEEL_PHYS_RAM_SIZE      0x00002400) # 9 KB

# Fixed top-of-SRAM retained regions (32-byte aligned)
set(KEEL_FAULT_RAM_SIZE     0x00000040) # 64 B: always pinned for crash persistence
set(KEEL_HANDOFF_RAM_SIZE   0x00000080) # 128 B: Boot <-> App handoff (0 B in standalone)

# Multi-firmware slots (products adding app2/kv simply split the app region here)
keel_mem_define_slot(boot ORIGIN 0x08000000 SIZE 0x00003000 EXEC) # 12 KB bootloader
keel_mem_define_slot(app  ORIGIN 0x08003000 SIZE 0x0000D000 EXEC) # 52 KB primary app
