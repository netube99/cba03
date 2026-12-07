# AGENTS.md — AI & Developer Collaboration Baseline

## 0. Supreme Engineering Philosophy — Restraint & Practical Quality (最高准则：克制与极简)
This repository's highest principle is **restrained minimalism with high real-world engineering quality** — never ceremony, compliance theater, or framework bloat:
1. **Solve Real Failure Modes Only**: Every file, option, preset, script, and dependency must fix or prevent a concrete embedded hardware/runtime/architecture failure. Never add features merely to check off "enterprise/certification/open-source optics" lists.
2. **Minimum Necessary Mechanism**: Rely on compiler and linker physics first (`-Werror`, `-Wstack-usage`, target-scoped CMake visibility, `keel_newlib_noheap`, `--gc-sections`, `--print-memory-usage`) instead of building custom Python verification frameworks, redundant binary/budget wrappers, or extra external tool dependencies.
3. **Explicit Anti-Goals (Do NOT Add Unprompted)**:
   - No global `hal/` abstraction layer.
   - No lint/format-exempt `generated/` backdoors inside `bsp/` (vendor GUI codegen stays in untracked `tmp/` and is distilled into clean BARR-C:2018 code).
   - No virtual/emulated reference boards (e.g., QEMU boards) or heavy emulator dependencies in the starter template.
   - No custom one-size-fits-all OTA/bootloader binary patching or image-packing scripts (real products define their own bootloader/signing format).
   - No ceremonial compliance/governance document sprawl (`SECURITY.md`, ADR bureaucracies, devcontainers, etc.) that adds maintenance noise without improving firmware reliability.

## 1. Core Invariants
1. **Architecture**: Follow [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). Keep `third_party/` strictly read-only; keep `core/`, `drivers/`, and portable `middleware/` free of vendor SDK, RTOS, or board/MCU headers; keep reusable `drivers/` passive and self-contained via injected `*_ops_t` callbacks (no global `hal/` layer). In FreeRTOS projects, `app/` (and opt-in `middleware/rtos/`) may use native FreeRTOS APIs while remaining free of vendor SDK or board/MCU headers.
2. **Coding Standard & Zero Code-Gen Backdoors**: Follow **BARR-C:2018** in [docs/CODING_STYLE.md](docs/CODING_STYLE.md). **Never commit raw vendor GUI-generated code** (STM32CubeMX, AT32 Work Bench, TI SysConfig, NXP MCUXpresso) into `bsp/` or create lint/format-exempt `generated/` backdoors inside the repository. Place vendor code-generator projects in untracked `tmp/`, extract only the minimal verified register/clock/pin/DMA setup sequences, and rewrite them cleanly into BARR-C:2018-compliant `bsp/mcu/` and `bsp/boards/` modules.
3. **FreeRTOS App Discipline**: Static allocation only (`xTaskCreateStatic`, `xQueueCreateStatic`, `StaticTask_t`, `StaticQueue_t`; zero dynamic heap); serialize shared `LOG_*` output via `log_set_lock()` with `osal_mutex_t` (and use `log_enter_panic_mode()` + `bsp_emergency_write()` on assert/fatal paths); keep `app_run(max_cycles)` testable on `host_sim` / `host_sim_freertos` (use `#ifdef KEEL_FREERTOS_PORT_POSIX` for host stack sizing and `vTaskEndScheduler()`).

## 2. Reference Patterns (Read Existing Code First)
- **Driver (`*_ops_t` dependency inversion)**: [drivers/led.h](drivers/led.h) & [drivers/led.c](drivers/led.c)
- **Thread-safe static middleware**: [middleware/kv.h](middleware/kv.h) & [middleware/kv.c](middleware/kv.c)
- **Board CMake & `host_sim` stubs**: [bsp/boards/host_sim/board.cmake](bsp/boards/host_sim/board.cmake) & [bsp/boards/host_sim/board_init.c](bsp/boards/host_sim/board_init.c)
- **Host unit tests**: [tests/test_unit.c](tests/test_unit.c)

## 3. BSP / MCU Porting & Reference Board Governance
- **Before modifying or adding any real MCU/board under `bsp/`**, read [bsp/AGENTS.md](bsp/AGENTS.md).
- **Keep the reference board as a non-compiled exemplar**: `bsp/boards/at_start_l021/` and `bsp/mcu/at32l021/` serve as living reference implementations for MCU/board porting. Do **not** delete them prematurely when starting a new project.
- **Opt-in demo SDK**: `third_party/at32l021_sdk` has `update = none` in `.gitmodules` so it is **not** downloaded by default on `git clone --recursive` or `git submodule update --init`. Only fetch it manually when explicitly compiling the AT-START-L021 demo:
  - `git submodule update --init --checkout third_party/at32l021_sdk`
- **Detaching the demo in a product repo**:
  - Remove `at_start_l021*` entries from `CMakePresets.json` (this fully excludes `at_start_l021` from builds, `clang-tidy`, and `ci` while keeping its source files available as a read-only reference).
  - Rename `project(...)` in `CMakeLists.txt` and replace/trim demo logic in `app/` as needed.
  - For baremetal-only projects, you may optionally remove `bsp/rtos/`, `third_party/freertos_kernel`, `app/app_freertos.c`, and `*_freertos` presets.
  - Physical deletion of `bsp/boards/at_start_l021/`, `bsp/mcu/at32l021/`, `third_party/packs/`, and the `at32l021_sdk` entry in `.gitmodules` is strictly optional.
  - Run `python3 tools/check.py ci` to verify the product project builds and passes all tests.

## 4. Mandatory Verification Gates
Run and pass both gates before completing any change:
- `python3 tools/check.py all` (format check + layered DAG boundary + `clang-tidy` across all eligible presets)
- `python3 tools/check.py ci` (full `-DENABLE_WERROR=ON` build & test matrix auto-discovered from `CMakePresets.json`)
