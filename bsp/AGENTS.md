# bsp/AGENTS.md — Hardware, MCU & RTOS Porting Contract

Read this checklist whenever adding or modifying a real MCU (`bsp/mcu/<mcu>/`), board (`bsp/boards/<board>/`), linker script, or IRQ/fault handler.

## 1. New MCU Port (`bsp/mcu/<mcu>/`)
- **`mcu.cmake` SDK & Flag Isolation (Zero Global Pollution)**:
  - **Never** call directory-global `add_compile_definitions()` or `add_compile_options()` in `mcu.cmake` or `freertos.cmake` (that leaks MCU/RTOS macros into Zone A).
  - Define `keel_arch_flags INTERFACE` with pure CPU ISA/ABI/section flags (`-mcpu=...`, `-mthumb`, `-ffunction-sections`, `-fdata-sections`, `-g3`) and target link flags (`--specs=nano.specs`, `-Wl,--gc-sections`, `-Wl,--fatal-warnings`, `-Wl,--print-memory-usage`, `-Wl,--build-id=sha1`), linking `INTERFACE keel_repro_flags`.
  - Parameterize the exact silicon part via `KEEL_MCU_PART` (e.g., `AT32L021C8T7`) applied `PUBLIC` ONLY to the SDK target.
  - Wrap `third_party/<sdk>` in a dedicated `STATIC` library with `target_include_directories(... SYSTEM PUBLIC ...)`, `target_compile_options(... PRIVATE -w)`, and `target_link_libraries(... PRIVATE keel_arch_flags)`.
  - Expose ONLY `${BOARD_DIR}/cfg/sdk` (never the entire `${BOARD_DIR}`) as `PUBLIC` on the SDK target for board-provided `<mcu>_conf.h`.
  - Define `keel_mcu` as an `OBJECT` library containing MCU port sources and the vendor GCC startup assembly, linking `PUBLIC <sdk> keel_core` and `PRIVATE keel_arch_flags project_warnings`.
- **Zero Backdoors for Vendor GUI Code-Generators**:
  - Do **not** commit raw STM32CubeMX / AT32 Work Bench / TI SysConfig / MCUXpresso output into `bsp/` or add lint-exempt `generated/` directories.
  - Generate vendor reference projects under untracked `tmp/`, distill only the exact verified clock-tree, pinmux, DMA, or peripheral setup sequences, and write clean BARR-C:2018-compliant code under `bsp/mcu/<mcu>/` and `bsp/boards/<board>/`.
- **Opt-in shared kits (`bsp/mcu/common/`) — no `bsp/arch/` layer**:
  - `bsp/mcu/common/` is a flat, strictly opt-in toolkit grouped by prefix (`cortex_m*`, `newlib_noheap*`, `segger_rtt*`). None of its files are mandatory for non-matching ISAs or toolchains.
  - **Cortex-M MCUs**: include `bsp/mcu/common/cortex_m.cmake` in `mcu.cmake` and call `keel_mcu_add_cortex_m(CMSIS_HEADER "<device>.h")` to attach the shared `cortex_m_osal.c`, `cortex_m_systick.c`, `cortex_m_fault.c`, and `cortex_m_jump.c` (plus optional `cortex_m_dwt.h` on M3/M4/M7/M33). Only implement `uint32_t bsp_cpu_clock_hz(void)` in `bsp/mcu/<mcu>/clock.c` and call `cortex_m_systick_init()` when initializing the timebase. If read-only vendor `SystemInit()` hardcodes `SCB->VTOR = FLASH_BASE`, link `-Wl,--wrap=SystemInit` and restore `SCB->VTOR = &_isr_vector_start` in `keel_mcu` (`OBJECT` library) without touching `third_party/`.
  - **Other 32-bit C17 ISAs (RISC-V, TriCore, RH850, etc.)**: implement the 6 `core/osal_port.h` hooks, `bsp_cpu_clock_hz()`, 1 ms timebase, and fault persistence directly inside `bsp/mcu/<mcu>/` (only promote to flat `bsp/mcu/common/<isa>_*` once >=2 MCU families of that ISA share the code). If vendor startup assembly defines `_start`, add `-nostartfiles` to `keel_arch_flags` link options to avoid colliding with newlib `crt0.o`; if read-only vendor headers use bare GNU `asm` under strict `-std=c17`, scope `asm=__asm` strictly to the SDK target (`target_compile_definitions(<sdk> PUBLIC asm=__asm)`).
- **Hardware robustness**:
  - Clock init should fall back to an internal oscillator if external crystal startup times out; every hardware flag poll must have a bounded timeout returning `KEEL_ERR_TIMEOUT` (use wrap-safe `(uint32_t)(osal_port_tick_ms() - start) >= timeout_ms` once timebase is active).
  - Provide a tick-ISR-free bounded-polling emergency writer for `bsp_emergency_write()` so masked-IRQ assertions never deadlock waiting on the tick counter.
  - **Standby-persistent Tier-1 token**: On MCUs whose Standby/Shutdown modes power down SRAM, map `bsp_boot_token_*` to two 32-bit battery-backed registers (`token` + `~token` via `boot_token_encode()` / `boot_token_decode()`, e.g., `ERTC->dt1..dt2` on AT32L021) so fast-wakeup and rollback counters survive Standby.
- **Zero-heap newlib stubs (newlib-based GCC/Clang toolchains)**: Include `bsp/mcu/common/newlib_noheap.cmake` and link `keel_newlib_noheap` on embedded targets using newlib. By default (`KEEL_NOHEAP_LINK_REJECT=ON`), direct `malloc`/`calloc`/`realloc`/`free` calls are rejected at link time via `-Wl,--wrap=*` (while leaving `_malloc_r` unwrapped so stack `snprintf()` stays link-safe), and `_sbrk()` fails fast via `bsp_fatal(KEEL_ERR_NO_MEM)`.
- **SEGGER RTT diagnostic sink**: Use `keel_board_setup_diag()` (which includes `bsp/mcu/common/segger_rtt.cmake`) and wire `bsp_rtt_init()` / `bsp_rtt_log_sink` in Stage 2 (`KEEL_DIAG_BACKEND=rtt|both`). Override defaults (buffer sizes, `SEGGER_RTT_PRIO_BITS`, `SEGGER_RTT_LOGICAL_MAX_PRIO`) via an optional `bsp/boards/<board>/cfg/rtt/segger_rtt_board_cfg.h` — do not edit `third_party/segger_rtt/`.

## 2. New Board (`bsp/boards/<board>/`)
- **`board.cmake` checklist (Target-Scoped & Modular Board Assembly)**:
  - Use helpers from `cmake/keel_board_helpers.cmake` and `cmake/keel_memory_map.cmake`: `keel_board_setup_rev("1_0")`, `keel_memory_map_resolve()`, `keel_board_setup_rtos("<PORT>")`, and `keel_board_setup_diag()`.
  - Provide a single-source-of-truth `bsp/boards/<board>/memory_map.cmake` declaring physical Flash/RAM bounds, top-of-SRAM `RAM_FAULT`/`RAM_HANDOFF` sizes, and optional multi-firmware Flash slots via `keel_mem_define_slot()`. Keep generated `keel_memory_map.h` strictly `PRIVATE` to `keel_board`.
  - Compose `keel_board` (`OBJECT` library) from always-on `board_core.c` (zero App peripheral ISRs, zero forced linear startup policy) plus ONLY the opt-in domain `.c` files selected by the active target's `KEEL_BOARD_MODULES` (`diag`, `led`, `stage_default`, etc.). This prevents App strong `*_IRQHandler` symbols from leaking into Boot via `KEEP(*(.isr_vector))`.
  - Set `KEEL_MCU_PART` and include `bsp/mcu/<mcu>/mcu.cmake` + `bsp/mcu/common/newlib_noheap.cmake`.
  - For FreeRTOS targets beyond built-in ports (`ARM_CM0`, `ARM_CM3`, `ARM_CM4F`, `ARM_CM7`, `ARM_CM33_NTZ`, `RISC_V`, `POSIX`), set `KEEL_FREERTOS_PORT_SRCS` and `KEEL_FREERTOS_PORT_INC` before calling `keel_board_setup_rtos()`.
  - **Never** call `add_executable(firmware ...)` inside `board.cmake`. Export `keel_board` (`OBJECT`), set `BOARD_MAIN_SRC` (calling neutral `keel_target_run()` via `core/entry.h`), and provide `keel_board_configure_executable(<target>)` passing `-L${CMAKE_CURRENT_BINARY_DIR}/generated`, `-T${BOARD_LINKER_SCRIPT}`, and `LINK_DEPENDS` on both `${BOARD_LINKER_SCRIPT}` and `${KEEL_MEMORY_REGIONS_LD}`.
  - Place third-party config headers strictly in isolated `cfg/` subdirectories (`cfg/sdk/`, `cfg/freertos/`, `cfg/rtt/`) — never expose `${BOARD_DIR}` as `PUBLIC`.
  - Call `keel_configure_firmware_artifacts(${TARGET_NAME})` to emit tagged `.elf/.bin/.hex/.map` artifacts and memory footprint reports.
  - For pyOCD flash targets, expose `PYOCD_PROBE_UID`, `PYOCD_FREQ` (default `1000k`), and `PYOCD_EXTRA_ARGS`, and default to `-e sector` whenever `KEEL_ACTIVE_SLOT != standalone` so flashing an app slot never erases the bootloader.
- **Stage 1–3, Low-Power & `host_sim` parity**:
  - Keep `bsp/bsp.h` and optional board-domain headers (`bsp/bsp_boot.h`, `bsp/bsp_<domain>.h`) strictly hardware-free (enforced by `arch-boundary`); mirror any new contract symbol in `bsp/boards/host_sim/` so `host_sim` stays green.
  - Reset reason & WDT ownership: latch/clear hardware reset flags once per boot (App inherits latched flags from `RAM_HANDOFF` when `BOOT_HANDOFF_FLAG_HANDED_OFF` is set); fast-path Boot leaves WDT disabled so Apps retain full low-power Standby/Stop control; App transitions (`App1 <-> App2`, `App -> Boot`) always use soft-reset (`bsp_boot_reboot_to`) rather than direct jump.
  - `bsp_heartbeat_led()` defaults to a weak `NULL` return when the `led` module is omitted; `standalone` slot builds also link `bsp/bsp_boot_weak.c` so pure single-firmware boards need zero `bsp_boot_*` stubs in `board_core.c` (multi-firmware slot builds omit the weak stubs so missing `bsp_boot_*` symbols fail fast at link time).

## 3. Linker Script (`.ld`) Invariants
Standard Cortex-M boards may opt in to `bsp/mcu/common/keel_cortex_m_sections.ld` (pass `-L${CMAKE_SOURCE_DIR}/bsp/mcu/common`, add `keel_cortex_m_sections.ld` to `LINK_DEPENDS`, and write `INCLUDE keel_memory_regions.ld` + `INCLUDE keel_cortex_m_sections.ld`, optionally appending chip-specific `SECTIONS { ... }` blocks). Custom linker scripts must uphold all 6 invariants:
1. `INCLUDE keel_memory_regions.ld` (generated from `memory_map.cmake`) instead of hardcoding `MEMORY` or duplicating `.ld` scripts per target; assert VTOR alignment (`ORIGIN(FLASH) & (_keel_vtor_align - 1) == 0`).
2. Place `.fw_info` at fixed `ORIGIN(FLASH) + _keel_fw_info_offset` with `ASSERT((_isr_vector_end - _isr_vector_start) <= _keel_fw_info_offset)` and `KEEP(*(.fw_info))` + `KEEP(*(.note.gnu.build-id))`.
3. Export `_sram_start` and `_sram_end` from usable `RAM` (excluding retained top-of-SRAM regions) so `cortex_m_fault.c` never treats retained memory as stack.
4. Place `._stack (NOLOAD)` at the **bottom of `RAM`** (`_sstack` .. `_estack`) so main-stack overflow faults immediately instead of silently corrupting `.data`/`.bss`.
5. Pin `.ram_handoff (NOLOAD)` (`>RAM_HANDOFF`, 128 B multi-fw / 0 B standalone) and `.ram_fault (NOLOAD)` (`>RAM_FAULT`, 64 B always) at the **top of SRAM** (32-byte aligned) so fault records and handoff packets stay at invariant addresses across Boot and App regardless of `_Min_Stack_Size`.
6. Declare explicit `PHDRS` (`text` R|X, `data` R|W) so binutils does not emit RWX LOAD segment warnings under `-Wl,--fatal-warnings`.

## 4. Fault Capture, IRQs & FreeRTOS Overrides
- **Fault persistence & emergency shutdown (`bsp/mcu/common/cortex_m_fault.c`)**:
  - Shared `cortex_m_fault.c` pins `g_fault_rec` in `.ram_fault` (fixed top-of-SRAM 64 B `RAM_FAULT`) with dual-word `magic` + `~magic` + `owner_fw_id` + CRC32 persistence and DCache flush. Boot may inspect faults via non-clearing `bsp_peek_fault()`, while only the destination App consumes and clears via `bsp_last_fault()`.
  - Safety-critical boards (e.g., motor drives, power stages) should override the weak `void bsp_fault_emergency_hook(void)` to immediately disable hardware outputs before fault capture and reset.
- **RTOS vector coexistence**: Baremetal `SVC_Handler` and `PendSV_Handler` stubs in `cortex_m_fault.c` are automatically guarded with `#ifndef KEEL_USE_FREERTOS`.
- **Board-local FreeRTOS tuning**: Override kernel settings (e.g., `configMAX_PRIORITIES`, `configMINIMAL_STACK_SIZE`, `configPRIO_BITS`, `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`, `configUSE_TIMERS`) in `bsp/boards/<board>/cfg/freertos/freertos_port_cfg.h` (auto-included by `bsp/rtos/freertos/FreeRTOSConfig.h`) — do not edit the shared `FreeRTOSConfig.h` for board-specific values. When `configUSE_TIMERS` is set to `1`, `FreeRTOSConfig.h` supplies default timer task/queue macros and `osal_freertos.c` provides a weak static `vApplicationGetTimerTaskMemory()` automatically.
