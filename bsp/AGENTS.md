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
- **Required port symbols**:
  - Implement all 6 hooks declared in `core/osal_port.h`: `osal_port_irq_save`, `osal_port_irq_restore`, `osal_port_idle`, `osal_port_wfi_from_irq_disabled` (`__DSB(); __WFI(); __set_PRIMASK(saved_state);`), `osal_port_tick_ms`, and `osal_port_delay_ms`.
  - Implement `uint32_t bsp_cpu_clock_hz(void)` (consumed by `bsp/rtos/freertos/FreeRTOSConfig.h`).
  - In `SysTick_Handler`, increment the 1 ms monotonic tick and call `osal_freertos_systick_hook()` under `#ifdef KEEL_USE_FREERTOS`.
- **Hardware robustness**:
  - Clock init should fall back to an internal oscillator if external crystal startup times out; every hardware flag poll must have a bounded timeout returning `KEEL_ERR_TIMEOUT` (use wrap-safe `(uint32_t)(osal_port_tick_ms() - start) >= timeout_ms` once timebase is active).
  - Provide a SysTick-free bounded-polling emergency writer for `bsp_emergency_write()` so masked-IRQ assertions never deadlock waiting on `g_tick_ms`.
- **Zero-heap newlib stubs**: Include `bsp/mcu/common/newlib_noheap.cmake` and link `keel_newlib_noheap` on embedded targets so dynamic heap is impossible (`_sbrk` fails with `ENOMEM`).
- **SEGGER RTT diagnostic sink**: Use `keel_board_setup_diag()` (which includes `bsp/mcu/common/segger_rtt.cmake`) and wire `bsp_rtt_init()` / `bsp_rtt_log_sink` in Stage 2 (`KEEL_DIAG_BACKEND=rtt|both`). Override defaults (buffer sizes, `SEGGER_RTT_PRIO_BITS`, `SEGGER_RTT_LOGICAL_MAX_PRIO`) via an optional `bsp/boards/<board>/cfg/rtt/segger_rtt_board_cfg.h` — do not edit `third_party/segger_rtt/`.

## 2. New Board (`bsp/boards/<board>/`)
- **`board.cmake` checklist (Inverted Multi-Image Topology)**:
  - Use helpers from `cmake/keel_board_helpers.cmake`: `keel_board_setup_rev("1_0")`, `keel_board_setup_rtos("<PORT>")`, and `keel_board_setup_diag()`.
  - Set `KEEL_MCU_PART` and include `bsp/mcu/<mcu>/mcu.cmake` + `bsp/mcu/common/newlib_noheap.cmake`.
  - For FreeRTOS targets beyond built-in ports (`ARM_CM0`, `ARM_CM3`, `ARM_CM4F`, `ARM_CM7`, `ARM_CM33_NTZ`, `RISC_V`, `POSIX`), set `KEEL_FREERTOS_PORT_SRCS` and `KEEL_FREERTOS_PORT_INC` before calling `keel_board_setup_rtos()`.
  - **Never** call `add_executable(firmware ...)` inside `board.cmake`. Instead, export `keel_board` as an `OBJECT` library (guarantees `irq.c` overrides weak startup vectors), set `BOARD_MAIN_SRC`, and provide `keel_board_configure_executable(<target> [IMAGE_NAME ...] [LINKER_SCRIPT ...])` so one board can build multiple images (e.g., Bootloader + App).
  - Place third-party config headers strictly in isolated `cfg/` subdirectories (`cfg/sdk/`, `cfg/freertos/`, `cfg/rtt/`) — never expose `${BOARD_DIR}` as `PUBLIC`.
  - Call `keel_configure_firmware_artifacts(${TARGET_NAME} IMAGE_NAME ...)` to emit tagged `.elf/.bin/.hex/.map` artifacts and memory footprint reports.
  - Add matching presets in `CMakePresets.json` so `tools/check.py ci` auto-discovers and verifies them.
- **Stage 1–3 & `host_sim` parity**:
  - Stage 1 order: latch and clear reset-reason flags -> clock init -> watchdog enable -> 1 ms timebase init.
  - Keep `bsp/bsp.h` (or board-domain headers) hardware-free; mirror any new contract symbol in `bsp/boards/host_sim/` so `host_sim` stays green.
  - Split complex board peripherals by functional domain (`bsp_power.c`, `bsp_sensor.c`, etc.) rather than a single god-file.

## 3. Linker Script (`.ld`) Invariants
1. Place `.fw_info` and `.note.gnu.build-id` immediately after `.isr_vector` with `KEEP(*(.fw_info))` and `KEEP(*(.note.gnu.build-id))`.
2. Export `_sram_start` and `_sram_end` symbols from `MEMORY` so `irq.c` never hardcodes RAM bounds.
3. Place `._stack (NOLOAD)` at the **bottom of RAM** (`_sstack` .. `_estack`) so main-stack overflow faults immediately instead of silently corrupting `.data`/`.bss`.
4. Provide `.noinit (NOLOAD)` in RAM for cross-reset fault persistence.
5. Declare explicit `PHDRS` (`text` R|X, `data` R|W) so binutils does not emit RWX LOAD segment warnings under `-Wl,--fatal-warnings`.

## 4. Fault Capture, IRQs & FreeRTOS Overrides
- **Fault persistence (`irq.c`)**:
  - Store fault records in `CORE_SECTION(".noinit")` guarded by a dual-word `magic` + `~magic` check plus CRC32; flush DCache (`SCB_CleanDCache_by_Addr()` + `__DSB()`) before reset on cached cores; `bsp_last_fault()` reads and clears the record once.
  - `HardFault_Handler` (`naked` asm): extract active `MSP`/`PSP`, reset `MSP` to `_estack` **only when `MSP` has overflowed** (`< _sstack + 96` or `> _estack`) so valid shallow/ISR exception frames are never clobbered, validate frame bounds against `_sram_start.._sram_end`, save `pc`/`lr`/`psr`/`sp` + SCB fault registers (`cfsr`/`hfsr`/`mmfar`/`bfar` on CM3+), then `NVIC_SystemReset()`.
  - `bsp_fatal()`: `__disable_irq()`, save caller LR via `__builtin_return_address(0)`, then `NVIC_SystemReset()`.
- **RTOS vector coexistence**: Guard baremetal `SVC_Handler` and `PendSV_Handler` stubs with `#ifndef KEEL_USE_FREERTOS`.
- **Board-local FreeRTOS tuning**: Override kernel settings (e.g., `configMAX_PRIORITIES`, `configMINIMAL_STACK_SIZE`, `configPRIO_BITS`, `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`, `configUSE_TIMERS`) in `bsp/boards/<board>/cfg/freertos/freertos_port_cfg.h` (auto-included by `bsp/rtos/freertos/FreeRTOSConfig.h`) — do not edit the shared `FreeRTOSConfig.h` for board-specific values.
