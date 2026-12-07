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
  - **Cortex-M MCUs**: include `bsp/mcu/common/cortex_m.cmake` in `mcu.cmake` and call `keel_mcu_add_cortex_m(CMSIS_HEADER "<device>.h")` to attach the shared `cortex_m_osal.c`, `cortex_m_systick.c`, and `cortex_m_fault.c` (plus optional `cortex_m_dwt.h` on M3/M4/M7/M33). Only implement `uint32_t bsp_cpu_clock_hz(void)` in `bsp/mcu/<mcu>/clock.c` and call `cortex_m_systick_init()` in Stage 1.
  - **Other 32-bit C17 ISAs (RISC-V, TriCore, RH850, etc.)**: implement the 6 `core/osal_port.h` hooks, `bsp_cpu_clock_hz()`, 1 ms timebase, and fault persistence directly inside `bsp/mcu/<mcu>/` (only promote to flat `bsp/mcu/common/<isa>_*` once >=2 MCU families of that ISA share the code). If vendor startup assembly defines `_start`, add `-nostartfiles` to `keel_arch_flags` link options to avoid colliding with newlib `crt0.o`; if read-only vendor headers use bare GNU `asm` under strict `-std=c17`, scope `asm=__asm` strictly to the SDK target (`target_compile_definitions(<sdk> PUBLIC asm=__asm)`).
- **Hardware robustness**:
  - Clock init should fall back to an internal oscillator if external crystal startup times out; every hardware flag poll must have a bounded timeout returning `KEEL_ERR_TIMEOUT` (use wrap-safe `(uint32_t)(osal_port_tick_ms() - start) >= timeout_ms` once timebase is active).
  - Provide a tick-ISR-free bounded-polling emergency writer for `bsp_emergency_write()` so masked-IRQ assertions never deadlock waiting on the tick counter.
- **Zero-heap newlib stubs (newlib-based GCC/Clang toolchains)**: Include `bsp/mcu/common/newlib_noheap.cmake` and link `keel_newlib_noheap` on embedded targets using newlib so dynamic heap is impossible (`_sbrk` fails with `ENOMEM`).
- **SEGGER RTT diagnostic sink**: Use `keel_board_setup_diag()` (which includes `bsp/mcu/common/segger_rtt.cmake`) and wire `bsp_rtt_init()` / `bsp_rtt_log_sink` in Stage 2 (`KEEL_DIAG_BACKEND=rtt|both`). Override defaults (buffer sizes, `SEGGER_RTT_PRIO_BITS`, `SEGGER_RTT_LOGICAL_MAX_PRIO`) via an optional `bsp/boards/<board>/cfg/rtt/segger_rtt_board_cfg.h` — do not edit `third_party/segger_rtt/`.

## 2. New Board (`bsp/boards/<board>/`)
- **`board.cmake` checklist (Inverted Multi-Image Topology)**:
  - Use helpers from `cmake/keel_board_helpers.cmake`: `keel_board_setup_rev("1_0")`, `keel_board_setup_rtos("<PORT>")`, and `keel_board_setup_diag()`.
  - Set `KEEL_MCU_PART` and include `bsp/mcu/<mcu>/mcu.cmake` + `bsp/mcu/common/newlib_noheap.cmake`.
  - For FreeRTOS targets beyond built-in ports (`ARM_CM0`, `ARM_CM3`, `ARM_CM4F`, `ARM_CM7`, `ARM_CM33_NTZ`, `RISC_V`, `POSIX`), set `KEEL_FREERTOS_PORT_SRCS` and `KEEL_FREERTOS_PORT_INC` before calling `keel_board_setup_rtos()`.
  - **Never** call `add_executable(firmware ...)` inside `board.cmake`. Instead, export `keel_board` as an `OBJECT` library (guarantees board ISR overrides and weak hooks such as `bsp_fault_emergency_hook()` bind cleanly), set `BOARD_MAIN_SRC`, and provide `keel_board_configure_executable(<target> [IMAGE_NAME ...] [LINKER_SCRIPT ...])` so one board can build multiple images (e.g., Bootloader + App).
  - Place third-party config headers strictly in isolated `cfg/` subdirectories (`cfg/sdk/`, `cfg/freertos/`, `cfg/rtt/`) — never expose `${BOARD_DIR}` as `PUBLIC`.
  - Call `keel_configure_firmware_artifacts(${TARGET_NAME} IMAGE_NAME ...)` to emit tagged `.elf/.bin/.hex/.map` artifacts and memory footprint reports.
  - Add matching presets in `CMakePresets.json` so `tools/check.py ci` auto-discovers and verifies them.
- **Stage 1–3 & `host_sim` parity**:
  - Stage 1 order: latch and clear reset-reason flags -> clock init -> watchdog enable -> 1 ms timebase init.
  - Keep `bsp/bsp.h` and optional board-domain headers (`bsp/bsp_<domain>.h`, e.g., `bsp/bsp_motor.h`) strictly hardware-free (enforced by `arch-boundary`); mirror any new contract symbol in `bsp/boards/host_sim/` so `host_sim` stays green.
  - `bsp_heartbeat_led()` may return `NULL` on headless boards without a status LED.
  - Split complex board peripherals by functional domain (`bsp_power.c`, `bsp_sensor.c`, etc.) rather than a single god-file.
  - For pyOCD flash targets, expose `PYOCD_PROBE_UID`, `PYOCD_FREQ` (default `1000k`), and `PYOCD_EXTRA_ARGS` cache variables so boards with weak SWD lines or missing nRST can override flags without editing CMake.

## 3. Linker Script (`.ld`) Invariants
1. Place `.fw_info` and `.note.gnu.build-id` immediately after `.isr_vector` with `KEEP(*(.fw_info))` and `KEEP(*(.note.gnu.build-id))`.
2. Export `_sram_start` and `_sram_end` symbols from `MEMORY` so `cortex_m_fault.c` never hardcodes RAM bounds.
3. Place `._stack (NOLOAD)` at the **bottom of RAM** (`_sstack` .. `_estack`) so main-stack overflow faults immediately instead of silently corrupting `.data`/`.bss`.
4. Provide `.noinit (NOLOAD)` in RAM for cross-reset fault persistence.
5. Declare explicit `PHDRS` (`text` R|X, `data` R|W) so binutils does not emit RWX LOAD segment warnings under `-Wl,--fatal-warnings`.

## 4. Fault Capture, IRQs & FreeRTOS Overrides
- **Fault persistence & emergency shutdown (`bsp/mcu/common/cortex_m_fault.c`)**:
  - Shared `cortex_m_fault.c` implements `.noinit` dual-word `magic` + `~magic` + CRC32 persistence, DCache flush, overflow-safe `HardFault_Handler`, `NMI_Handler`, `bsp_last_fault()` (mapping `CFSR/HFSR/MMFAR/BFAR` into `bsp_fault_info_t.aux[0..3]` with `aux_desc = "cfsr/hfsr/mmfar/bfar"` on CM3+), and `bsp_fatal()`.
  - Safety-critical boards (e.g., motor drives, power stages) should override the weak `void bsp_fault_emergency_hook(void)` to immediately disable hardware outputs before fault capture and reset.
- **RTOS vector coexistence**: Baremetal `SVC_Handler` and `PendSV_Handler` stubs in `cortex_m_fault.c` are automatically guarded with `#ifndef KEEL_USE_FREERTOS`.
- **Board-local FreeRTOS tuning**: Override kernel settings (e.g., `configMAX_PRIORITIES`, `configMINIMAL_STACK_SIZE`, `configPRIO_BITS`, `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`, `configUSE_TIMERS`) in `bsp/boards/<board>/cfg/freertos/freertos_port_cfg.h` (auto-included by `bsp/rtos/freertos/FreeRTOSConfig.h`) — do not edit the shared `FreeRTOSConfig.h` for board-specific values.
