/* Opt-in shared Cortex-M linker sections template for keel.
 *
 * Requires prior `INCLUDE keel_memory_regions.ld` (defining FLASH, RAM,
 * RAM_HANDOFF, RAM_FAULT, _Min_Stack_Size, _keel_vtor_align, _keel_fw_info_offset).
 * Boards with extra chip-specific memory sections (e.g., CCMRAM, DTCM) may append
 * an additional `SECTIONS { ... }` block after including this file, or write a
 * custom linker script without including it.
 */

_sram_start = ORIGIN(RAM);
_sram_end   = ORIGIN(RAM) + LENGTH(RAM);

ASSERT((ORIGIN(FLASH) & (_keel_vtor_align - 1)) == 0,
       "FLASH ORIGIN violates VTOR alignment requirement");

PHDRS
{
  text PT_LOAD FLAGS(5); /* R | X */
  data PT_LOAD FLAGS(6); /* R | W */
}

SECTIONS
{
  .isr_vector :
  {
    . = ALIGN(4);
    _isr_vector_start = .;
    KEEP(*(.isr_vector))
    . = ALIGN(4);
    _isr_vector_end = .;
  } >FLASH :text

  ASSERT((_isr_vector_end - _isr_vector_start) <= _keel_fw_info_offset,
         ".isr_vector exceeds fixed _keel_fw_info_offset")

  /* Fixed-offset firmware metadata section so Boot can inspect slots deterministically */
  .fw_info (ORIGIN(FLASH) + _keel_fw_info_offset) :
  {
    . = ALIGN(4);
    KEEP(*(.fw_info))
    . = ALIGN(4);
  } >FLASH :text

  .note.gnu.build-id :
  {
    . = ALIGN(4);
    KEEP(*(.note.gnu.build-id))
    . = ALIGN(4);
  } >FLASH :text

  .text :
  {
    . = ALIGN(4);
    *(.text)
    *(.text*)
    *(.glue_7)
    *(.glue_7t)
    *(.eh_frame)
    KEEP(*(.init))
    KEEP(*(.fini))
    . = ALIGN(4);
    _etext = .;
  } >FLASH :text

  .rodata :
  {
    . = ALIGN(4);
    *(.rodata)
    *(.rodata*)
    . = ALIGN(4);
  } >FLASH :text

  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } >FLASH :text
  .ARM : {
    __exidx_start = .;
    *(.ARM.exidx*)
    __exidx_end = .;
  } >FLASH :text

  .preinit_array :
  {
    PROVIDE_HIDDEN(__preinit_array_start = .);
    KEEP(*(.preinit_array*))
    PROVIDE_HIDDEN(__preinit_array_end = .);
  } >FLASH :text
  .init_array :
  {
    PROVIDE_HIDDEN(__init_array_start = .);
    KEEP(*(SORT(.init_array.*)))
    KEEP(*(.init_array*))
    PROVIDE_HIDDEN(__init_array_end = .);
  } >FLASH :text
  .fini_array :
  {
    PROVIDE_HIDDEN(__fini_array_start = .);
    KEEP(*(SORT(.fini_array.*)))
    KEEP(*(.fini_array*))
    PROVIDE_HIDDEN(__fini_array_end = .);
  } >FLASH :text

  /* Place stack at the bottom of RAM so overflow triggers an immediate HardFault */
  ._stack (NOLOAD) :
  {
    . = ALIGN(8);
    _sstack = .;
    . = . + _Min_Stack_Size;
    . = ALIGN(8);
    _estack = .;
  } >RAM

  .noinit (NOLOAD) :
  {
    . = ALIGN(4);
    *(.noinit)
    *(.noinit*)
    . = ALIGN(4);
  } >RAM

  _sidata = LOADADDR(.data);

  .data :
  {
    . = ALIGN(4);
    _sdata = .;
    *(.data)
    *(.data*)
    . = ALIGN(4);
    _edata = .;
  } >RAM AT> FLASH :data

  . = ALIGN(4);
  .bss (NOLOAD) :
  {
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
    PROVIDE(end = .);
    PROVIDE(_end = .);
  } >RAM

  /* Fixed top-of-SRAM retained slots (invariant across boot and app stack sizes) */
  .ram_handoff (NOLOAD) :
  {
    . = ALIGN(4);
    _sram_handoff = .;
    KEEP(*(.ram_handoff))
    KEEP(*(.ram_handoff*))
    . = ALIGN(4);
    _eram_handoff = .;
  } >RAM_HANDOFF

  .ram_fault (NOLOAD) :
  {
    . = ALIGN(4);
    _sram_fault = .;
    KEEP(*(.ram_fault))
    KEEP(*(.ram_fault*))
    . = ALIGN(4);
    _eram_fault = .;
  } >RAM_FAULT

  .ARM.attributes 0 : { *(.ARM.attributes) }
}
