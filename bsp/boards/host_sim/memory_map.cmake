# Logical memory map for host_sim (exercises the same SSOT validation & header pipeline as MCU boards)

set(KEEL_PHYS_FLASH_ORIGIN  0x08000000)
set(KEEL_PHYS_FLASH_SIZE    0x00040000) # 256 KB logical Flash
set(KEEL_FLASH_PAGE_SIZE    0x00000400) # 1 KB
set(KEEL_VTOR_ALIGN         0x00000100) # 256 B
set(KEEL_FW_INFO_OFFSET     0x00000100) # 256 B
set(KEEL_PHYS_RAM_ORIGIN    0x20000000)
set(KEEL_PHYS_RAM_SIZE      0x00010000) # 64 KB logical RAM

set(KEEL_FAULT_RAM_SIZE     0x00000040) # 64 B
set(KEEL_HANDOFF_RAM_SIZE   0x00000080) # 128 B

keel_mem_define_slot(boot ORIGIN 0x08000000 SIZE 0x00004000 EXEC) # 16 KB
keel_mem_define_slot(app  ORIGIN 0x08004000 SIZE 0x0003C000 EXEC) # 240 KB
