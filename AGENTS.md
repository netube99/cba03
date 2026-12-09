# AGENTS.md — AI & Developer Collaboration Baseline

## 0. Guiding Philosophy — Restrained, Practical, Disciplined (指导思想：克制、务实、规范)
`keel` is an embedded MCU software development and engineering management system guided by **restraint, practicality, and discipline** — never ceremony, compliance theater, or framework bloat:
1. **Solve Real Failure Modes Only**: Every file, option, preset, script, and dependency must fix or prevent a concrete embedded hardware/runtime/architecture failure. Never add features merely to check off "enterprise/certification/open-source optics" lists.
2. **Minimum Necessary Mechanism**: Rely on compiler and linker physics first (`-Werror`, `-Wstack-usage`, target-scoped CMake visibility, `keel_newlib_noheap`, `--gc-sections`, `--print-memory-usage`) instead of building custom Python verification frameworks, redundant binary/budget wrappers, or extra external tool dependencies.
3. **Explicit Anti-Goals (Do NOT Add Unprompted)**:
   - No global `hal/` abstraction layer.
   - No lint/format-exempt `generated/` backdoors inside `bsp/` (vendor GUI codegen stays in untracked `tmp/` and is distilled into clean BARR-C:2018 code).
   - No virtual/emulated reference boards (e.g., QEMU boards) or heavy emulator dependencies in `keel`.
   - No custom one-size-fits-all OTA/bootloader binary patching or image-packing scripts (real products define their own bootloader/signing format).
   - No ceremonial compliance/governance document sprawl (`SECURITY.md`, ADR bureaucracies, devcontainers, etc.) that adds maintenance noise without improving firmware reliability.

## 1. Core Invariants
1. **Architecture & Isolation**: Follow [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md). Keep `third_party/` strictly read-only; keep `core/`, `drivers/`, and portable `middleware/` free of vendor SDK, RTOS, or board/MCU headers; keep reusable `drivers/` passive via injected `*_ops_t` callbacks. Firmware units live under `targets/<name>/` with strict horizontal isolation (no cross-target includes) and vertical isolation declared in `targets/<name>/target.cmake` (`KEEL_TARGET_ALLOWED_OSAL`, `KEEL_TARGET_USE_DRIVERS`, `KEEL_TARGET_USE_MIDDLEWARE`, `KEEL_BOARD_MODULES`). In FreeRTOS-enabled targets, `targets/<name>/` (and opt-in `middleware/rtos/`) may use native FreeRTOS APIs while remaining free of vendor SDK or board/MCU headers. Never place App peripheral ISRs in `board_core.c`.
2. **Coding Standard**: Follow ISO **C17** (`CMAKE_C_EXTENSIONS OFF`) and **BARR-C:2018** in [docs/CODING_STYLE.md](docs/CODING_STYLE.md). Distill any vendor GUI code-generator output from untracked `tmp/` into minimal, BARR-C:2018-compliant `bsp/mcu/` and `bsp/boards/` modules.
3. **FreeRTOS & Multi-Firmware ABI Discipline**: Static allocation only (`xTaskCreateStatic`, `xQueueCreateStatic`, `StaticTask_t`, `StaticQueue_t`; zero dynamic heap); serialize shared `LOG_*` output via `log_set_lock()` with `osal_mutex_t` (and use `log_enter_panic_mode()` + `bsp_emergency_write()` on assert/fatal paths); keep `keel_target_run(max_cycles)` (`core/entry.h`) testable on `host_sim` / `host_sim_freertos` / `host_sim_boot` (use `#ifdef KEEL_FREERTOS_PORT_POSIX` for host stack sizing and `vTaskEndScheduler()`). For Bootloader & cross-firmware contracts (`targets/boot/`, `core/boot_handoff.h`, `core/fw_info.h`): keep Boot baremetal-only (`KEEL_TARGET_ALLOWED_OSAL "baremetal"`), never modify existing field offsets (append new fields at the end only, queried via compiler-populated `struct_size` / `BOOT_HANDOFF_HAS_FIELD()` / `FW_INFO_HAS_FIELD()`, never manual minor-version counters), derive `boot_caps` at compile time from Boot's `BOOT_FEAT_*` SSOT flags, keep golden-byte ABI tests in `tests/test_unit.c` green, and ship factories only from tagged, regression-tested `boot-vX.Y.Z` release artifacts.
4. **Reference Naming (`demo_` Prefix)**: All non-product reference boards, MCUs, and presets MUST be prefixed with `demo_` (e.g., `demo_at_start_l021`, `demo_at32l021`) so reference exemplars never mix with real product targets.

## 2. Reference Patterns (Read Existing Code First)
- **Driver (`*_ops_t` dependency inversion)**: [drivers/led.h](drivers/led.h) & [drivers/led.c](drivers/led.c)
- **Thread-safe static middleware**: [middleware/kv.h](middleware/kv.h) & [middleware/kv.c](middleware/kv.c)
- **Board CMake, SSOT memory map & `host_sim` stubs**: [bsp/boards/host_sim/board.cmake](bsp/boards/host_sim/board.cmake), [bsp/boards/host_sim/memory_map.cmake](bsp/boards/host_sim/memory_map.cmake), & [bsp/boards/host_sim/board_core.c](bsp/boards/host_sim/board_core.c)
- **Multi-firmware targets & ABI handoff**: [targets/boot/target.cmake](targets/boot/target.cmake), [targets/app/target.cmake](targets/app/target.cmake), & [core/boot_handoff.h](core/boot_handoff.h)
- **Host unit & lifecycle tests**: [tests/test_unit.c](tests/test_unit.c) & [tests/test_boot_lifecycle.c](tests/test_boot_lifecycle.c)

## 3. BSP / MCU Porting & Reference Board Governance
- **Before modifying or adding any real MCU/board under `bsp/`**, read [bsp/AGENTS.md](bsp/AGENTS.md).
- **Keep the reference board as a non-compiled exemplar**: `bsp/boards/demo_at_start_l021/` and `bsp/mcu/demo_at32l021/` serve as living reference implementations for MCU/board porting (prefixed with `demo_` to stay clearly separated from real product boards/MCUs). Do **not** delete them prematurely when starting a new project.
- **Opt-in demo SDK**: `third_party/at32l021_sdk` has `update = none` in `.gitmodules` so it is **not** downloaded by default on `git clone --recursive` or `git submodule update --init`. Only fetch it manually when explicitly compiling the AT-START-L021 demo:
  - `git submodule update --init --checkout third_party/at32l021_sdk`
- **Frozen release-tag delivery & product customization**:
  - Downstream product repositories initialize from a frozen `keel` release tag snapshot without tracking or merging upstream `keel` updates. Modify root `CMakeLists.txt` (e.g., `project(...)`, product `drivers/` and `middleware/` sources, or standard libraries such as `m`) and local framework files directly as needed by the product.
- **Detaching the demo or switching to single-firmware-only in a product repo**:
  - Remove `demo_at_start_l021*` entries from `CMakePresets.json` and remove the opt-in `third_party/at32l021_sdk` fetch step from `.github/workflows/ci.yml` (this fully excludes `demo_at_start_l021` from builds, `clang-tidy`, and `ci` while keeping its source files available as a read-only reference).
  - For single-firmware-only products, delete `targets/boot/` and remove `*_boot` / `demo_at_start_l021_app` presets from `CMakePresets.json` (`KEEL_TARGET` auto-selects the sole remaining target and defaults to `KEEL_MEMORY_SLOT=standalone` at Flash base with `RAM_HANDOFF = 0 B`, and `bsp/bsp_boot_weak.c` supplies default weak `bsp_boot_*` stubs so single-firmware boards need zero Bootloader boilerplate in `board_core.c`).
  - Rename `project(...)` in `CMakeLists.txt` and replace/trim demo logic in `targets/app/` as needed.
  - For baremetal-only projects, you may optionally remove `bsp/rtos/`, `third_party/freertos_kernel`, `targets/app/app_freertos.c`, and `*_freertos` presets.
  - Physical deletion of `bsp/boards/demo_at_start_l021/`, `bsp/mcu/demo_at32l021/`, `third_party/packs/`, and the `at32l021_sdk` entry in `.gitmodules` is strictly optional.
  - Run `python3 tools/check.py ci` to verify the product project builds and passes all tests.

## 4. Mandatory Verification Gates
- **Full pre-completion gate**: Run and pass `python3 tools/check.py ci` (which is a strict superset of `all`: format check + layered DAG boundary + parallel `clang-tidy` + full `-DENABLE_WERROR=ON` build & host/ctest matrix auto-discovered from `CMakePresets.json`).
- **Fast local inner-loop gates**: Use `python3 tools/check.py arch` (<100 ms boundary check), `python3 tools/check.py lint --preset <name>` (single-preset `clang-tidy`), or `python3 tools/check.py all` (format + arch + full `clang-tidy` without building).
