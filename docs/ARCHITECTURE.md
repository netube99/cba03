# Architecture & Engineering Governance Guide

## 1. System Positioning & Guiding Philosophy

`keel` is an **Embedded MCU Software Development & Engineering Management System** for 32-bit MCUs. It provides a unified engineering backbone governing repository organization, hardware/OS decoupling, single- and multi-firmware lifecycles, reproducible builds, and automated quality verification across the full lifespan of mass-produced hardware.

Every architectural choice in `keel` is governed by three principles — **Restrained, Practical, Disciplined (克制、务实、规范)**:

1. **Restrained (克制)**:
   - Use the **smallest necessary mechanism** that solves a real engineering failure mode.
   - Rely on compiler, linker, and CMake physics (`-Werror`, `-Wstack-usage`, `--gc-sections`, `MEMORY`/`ASSERT`, `keel_newlib_noheap`, target-scoped visibility) rather than custom Python build frameworks, global HAL layers, virtual boards, or one-size-fits-all OTA packers.
   - Never add speculative abstractions or compliance theater; product-specific packs belong in the product repository, not the universal system.
2. **Practical (务实)**:
   - Design around real production hardware realities: field-frozen bootloaders vs. multi-year App OTA iterations, Standby SRAM power-loss, VTOR clobber in read-only vendor SDKs, strong ISR retention under `--gc-sections`, hard real-time interrupts, and zero-overhead single-firmware fallback.
   - Prefer **libraries over frameworks** (vendor SDKs and RTOS stay strictly read-only in `third_party/`; startup and control flow belong to this repository) and **compile-time over run-time** (static allocation, static descriptors, zero `malloc` registries).
3. **Disciplined (规范)**:
   - Every architectural boundary must be **machine-verifiable** rather than enforced only by prose: BARR-C:2018 formatting, `clang-tidy`, strict horizontal/vertical `#include` whitelists (`tools/check.py`), ABI golden-byte tests, and zero vendor GUI code-generator backdoors.

---

## 2. Layered Architecture & Dependency Governance

### 2.1 5-Layer Flat Unidirectional DAG

```text
targets/<t>/ ──┬──> bsp/bsp.h, bsp/bsp_*.h (hardware-free board contracts)
               ├──> middleware/            (only if KEEL_TARGET_USE_MIDDLEWARE=ON)
               ├──> drivers/               (only if KEEL_TARGET_USE_DRIVERS=ON)
               └──> core/                  (zero-hardware primitives + entry.h + boot_handoff.h)

middleware/  ──> drivers/, core/
drivers/     ──> core/

bsp/bsp*.h          ──> drivers/, core/
bsp/boards/<board>/ ──> bsp/bsp*.h, drivers/, bsp/mcu/<mcu>/, core/  (never targets/*)
bsp/mcu/<mcu>/      ──> core/, third_party/                          (never targets/* or boards/*)
bsp/rtos/<rtos>/    ──> core/, third_party/
```

- **Flat layout**: Each layer keeps `.h` and `.c` side-by-side without `include/<mod>/` + `src/` nesting or per-module `CMakeLists.txt`. Headers use repository-root include paths (e.g., `#include "core/log.h"`, `#include "drivers/led.h"`, `#include "bsp/bsp_boot.h"`).
- **No Global HAL (Driver `*_ops_t` Dependency Inversion)**: Instead of wrapping every MCU peripheral in a lowest-common-denominator `hal/` layer, each reusable driver under `drivers/` stays strictly passive and defines its own minimal `*_ops_t` callback contract (FatFs / LittleFS / LVGL pattern). `bsp/` talks directly to the native vendor SDK and injects those callbacks into driver instances.

### 2.2 Layer Responsibilities & Two-Zone OS Boundary

| Layer | Role | OS & Hardware Rules |
| :--- | :--- | :--- |
| `core/` | Zero-hardware primitives (`types.h`, `err.h`, `crc32.h`, `assert.h`, `log.h`, `ringbuf.h`, `fw_info.h`, `entry.h`, `boot_handoff.h`) and passive `osal.h` (backed by `core/osal_port.h`) | **Zone A (Always OS- & HW-agnostic)**: zero vendor SDK, RTOS, raw `third_party/`, or concrete `bsp/mcu`/`bsp/boards`/`bsp/rtos` includes |
| `drivers/` | Chip-independent, strictly passive external/on-board device drivers (`*_ops_t`) | **Zone A**: depends only on `core/` and `drivers/`; never spawns tasks |
| `middleware/` | Stateful reusable subsystems (e.g., thread-safe static `kv`, filesystems, protocol codecs); portable zero-dep third-party libs may be exposed via `SYSTEM` includes if host-testable | **Zone A** for portable `middleware/*.{c,h}`; opt-in `middleware/rtos/` is **Zone B** (native FreeRTOS APIs allowed, still zero SDK/BSP) |
| `targets/<t>/` | Independent firmware units (`targets/app/`, `targets/boot/`, optional `targets/app2/`), each governed by a declarative `target.cmake` | **Horizontal isolation**: zero cross-includes between `targets/<A>/` and `targets/<B>/`. **Vertical isolation**: `drivers/`, `middleware/`, and Zone B FreeRTOS headers are allowed only when declared in `target.cmake` |
| `bsp/` | Sole hardware-aware boundary, split orthogonally into reusable MCU support (`bsp/mcu/<mcu>/`), modular boards (`bsp/boards/<board>/`), and RTOS ports (`bsp/rtos/`) | Exposes only hardware-free contracts (`bsp/bsp.h`, `bsp/bsp_*.h`); never includes `targets/*` (invokes neutral `keel_target_run()` via `core/entry.h`) |
| `third_party/` | Vendor SDKs, CMSIS, FreeRTOS-Kernel, SEGGER RTT, flashing packs | **Strictly read-only**: included as `SYSTEM`, compiled with `-w`, never formatted or patched in place |

---

## 3. Multi-Firmware Lifecycle & Bootloader Compatibility

Managing `boot` + `app1` + `app2` in one repository is a **long-term production governance problem**: field-deployed bootloaders are effectively immutable, while applications evolve over years of OTA releases.

### 3.1 Three-Tier Sharing Boundary

| Tier | Scope | Governance Rule |
| :--- | :--- | :--- |
| **Tier 1 — Frozen Binary Contracts** | `memory_map.cmake` (slot offsets & fixed retained RAM), `core/fw_info.h`, `core/boot_handoff.h` | **Append-only forever**: existing field offsets, magics, and semantics never break; guarded by `_Static_assert`, linker `ASSERT`, and frozen golden-byte host tests |
| **Tier 2 — Controlled Source Sharing** | `core/` (baremetal subset), `bsp/mcu/<mcu>/`, `third_party/<sdk>`, `revs/rev_X_Y.h` | Independently compiled into each target; Boot locks `KEEL_TARGET_ALLOWED_OSAL "baremetal"`, compiles out `LOG_*` (`KEEL_TARGET_LOG_LEVEL "NONE"`), and enforces tighter `-Wstack-usage` |
| **Tier 3 — Strict Physical Isolation** | `bsp/rtos/`, `third_party/freertos_kernel`, `middleware/`, App-only `KEEL_BOARD_MODULES`, sibling `targets/*` | Excluded from Boot's CMake link graph and blocked at source level by `tools/check.py` |

- **Zero runtime binary coupling**: Boot and App are always independently linked executables with no shared syscall/jump tables.
- **Production release discipline**: CI builds `boot` on every commit as a regression canary, while factories flash only pinned, hardware-qualified release tags (e.g., `boot-v1.0.0`). Per-target `KEEL_TARGET_VERSION` decouples Boot's semantic version from App releases.

### 3.2 Four-Way Cross-Version Compatibility (`Old/New Boot × Old/New App`)

1. **Fixed-Offset Firmware Identity (`core/fw_info.h`, ABI v1, 128 B)**:
   - Frozen 8-byte header (`magic`, `abi_major`, `struct_size`), linked at fixed `ORIGIN(FLASH) + _keel_fw_info_offset` (enforced by linker `ASSERT`), carrying `fw_id`, `image_origin`, `target[16]`, and per-target SemVer. Decoded via `fw_info_decode_raw()` + `FW_INFO_HAS_FIELD()` for forward/backward size compatibility so old factory Bootloaders safely accept newer OTA Apps without dirty tail reads.
2. **Self-Sizing, Prefix-CRC Handoff (`core/boot_handoff.h`)**:
   - Frozen 20-byte header with `crc32` at fixed offset `16` covering `[0..15] + [20..struct_size)`.
   - `struct_size` is populated automatically via `sizeof(*pkt)` and queried via `BOOT_HANDOFF_HAS_FIELD(pkt, field)` — eliminating manual minor-version drift.
   - `boot_caps` is derived at compile time from Boot's `BOOT_FEAT_*` SSOT flags — gating both code paths and capability bits with zero drift.
   - Older peers validate and ignore unknown trailing bytes; newer peers zero-default missing trailing fields.
3. **Two-Tier Retained Storage**:
   - **Tier 1 (Backup Registers, 8 B: `token` + `~token`)**: Survives Standby/Shutdown SRAM power-loss; carries wake/target owner, mode (`NORMAL` / `STANDBY_FAST` / `DFU` / `BOOT_TARGET`), unconfirmed attempt counter, and confirmed flag.
   - **Tier 2 (Fixed Top-of-SRAM, 32-byte aligned)**:
     - `RAM_FAULT` (64 B, always present in standalone and multi-firmware): exclusively owned by `cortex_m_fault.c` with `owner_fw_id` and CRC32. Boot may inspect via non-clearing `bsp_peek_fault()`; only the destination App consumes and clears via `bsp_last_fault()`.
     - `RAM_HANDOFF` (128 B in multi-firmware; `0 B` in standalone): decoupled from `RAM_FAULT` so HardFault capture can never corrupt handoff state and stack-size changes never shift addresses.

---

## 4. Modular BSP & Hardware Lifecycle

### 4.1 Hardware Facts vs. Target Lifecycle Policy

- **Shared hardware facts (SSOT)**: Each board shares `revs/rev_X_Y.h` (pinouts), `memory_map.cmake` (partitions), and one unified linker script across all targets.
- **Selective peripheral assembly (`board_core.c` + `KEEL_BOARD_MODULES`)**:
  - `board_core.c` is always compiled and stays minimal (clock primitives, reset-reason latch, explicit watchdog init/kick, `bsp_boot.h` implementation) with **zero App peripheral ISRs** and **zero forced linear startup**.
  - Cohesive domain modules (`bsp_diag.c`, `bsp_led.c`, `bsp_stage_default.c`, and product domains like `bsp_motor.c`, `bsp_can.c`, `bsp_power.c`) are compiled **only** when listed in the active target's `KEEL_BOARD_MODULES`. Because `keel_board` is an `OBJECT` library and `.isr_vector` is `KEEP`, excluding unused modules at CMake level prevents strong `*_IRQHandler` symbols and DMA buffers from leaking into Boot.

### 4.2 Startup, Jumps, Low-Power & Watchdog Contracts

- **Standard Apps (`stage_default`)**: Follow the deterministic 4-stage startup (`bsp_stage1_early_init` → `bsp_stage2_diag_init` → `bsp_stage3_device_init` + `bsp_boot_confirm_image()` → Stage 4 loop/scheduler).
- **Boot & Non-Linear Apps**: Omit `stage_default` and call narrow `bsp_*` / `bsp_boot_*` primitives directly:
  - **Standby Fast-Path**: On Standby wakeup (SRAM cleared, Tier-1 backup token preserved), Boot runs on reset-default RC clock with zero PLL, UART, or WDT setup and jumps straight back to the sleeping owner slot.
  - **Transition Topology**: `App1 <-> App2` and `App -> Boot` always use soft-reset (`bsp_boot_reboot_to`) so silicon resets DMA, NVIC, PLL, MPU, and RTOS PSP atomically. Only `Boot -> App` jumps directly via audited `cortex_m_jump_to_image()` (IRQs masked, SysTick/NVIC cleared, VTOR updated, atomic register-only `msr msp + bx`).
  - **VTOR Protection on Read-Only SDKs**: Where vendor `SystemInit()` hardcodes `SCB->VTOR = FLASH_BASE`, MCU ports wrap it via `-Wl,--wrap=SystemInit` inside `keel_mcu` to restore `SCB->VTOR = &_isr_vector_start` without patching `third_party/`.
  - **Reset-Reason Forwarding**: Boot latches and clears hardware reset flags once and sets `BOOT_HANDOFF_FLAG_HANDED_OFF`; App inherits and clears that one-shot bit automatically (standalone apps without Boot read hardware registers directly, with zero `#ifdef` branching).
  - **Watchdog & Rollback**: Fast-path Boot leaves WDT disabled so Apps retain full low-power control; Apps explicitly own `bsp_watchdog_init(timeout_ms)` and call `bsp_boot_confirm_image()` once healthy. Consecutive unconfirmed failures trigger automatic rollback to the primary slot.
- **Hard Real-Time ISR Priority Contract (Cortex-M3/M4F/M33)**:
  - Priority `0 .. (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY - 1)`: Hard real-time ISRs (e.g., FOC PWM/ADC, overcurrent) — zero FreeRTOS or `osal_*_from_isr` calls; communicate via lock-free double-buffering or `core/ringbuf.h`.
  - Priority `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY .. lowest`: RTOS-aware ISRs (DMA, UART, EMAC, DRDY) — may call `osal_sem_give_from_isr` or native FreeRTOS `FromISR` APIs.

---

## 5. Build, Memory Map SSOT & Artifact Governance

- **One Target per Configure**: Each preset builds into an isolated `build/<presetName>/` tree with its own `compile_commands.json`, `KEEL_OSAL_BACKEND`, `KEEL_DIAG_BACKEND`, optimization flags, and linker region — supporting both single-firmware (`KEEL_MEMORY_SLOT=standalone`, full Flash, `RAM_HANDOFF = 0 B`) and multi-firmware slots seamlessly.
- **Memory Map SSOT**: `bsp/boards/<board>/memory_map.cmake` is validated at configure time by `cmake/keel_memory_map.cmake` (bounds, pairwise non-overlap, erase-page and VTOR alignment, 32-byte retained RAM alignment) and generates `keel_memory_regions.ld` (ingested by the single board `.ld` via `INCLUDE` with `LINK_DEPENDS`) plus `PRIVATE` `keel_memory_map.h`.
- **Reproducible Artifacts & Safe Flashing**: `-fmacro-prefix-map` and `-fdebug-prefix-map` strip host paths; `cmake/fw_meta.cmake` injects per-target metadata into `.fw_info`; embedded builds emit `<board>_rev<rev>_<target>_<hash>[-dirty].{elf,bin,hex,map}` plus a Berkeley size report. Non-standalone `flash` targets default to sector erase (`-e sector`) so flashing an app never erases the bootloader.
- **Target Design Envelope**:
  - Language standard: strict **ISO C17** (`CMAKE_C_STANDARD=17`, `CMAKE_C_EXTENSIONS=OFF`), with C++17 header compatibility verified on host.
  - Target ISA / ABI: 32-bit flat-address-space MCUs with `CHAR_BIT == 8` (ARM Cortex-M, RISC-V RV32, TriCore, RH850). Out of scope: 8-bit / segmented MCUs (8051) and non-8-bit-`char` DSPs (TI C2000).
  - Memory floor: `>= 16 KB Flash / >= 4 KB RAM` (baremetal) and `>= 32 KB Flash / >= 8 KB RAM` (FreeRTOS).
- **Zero Code-Generator Backdoors**: Vendor GUI projects (CubeMX, AT32 Work Bench, SysConfig, MCUXpresso) stay strictly in untracked `tmp/`; only minimal distilled, BARR-C:2018-compliant setup code enters `bsp/`.

---

## 6. Evolution Playbook & Automated Gates

### Capability Placement
- Zero-dependency language/runtime/handoff primitives → `core/`
- Chip-independent passive device drivers (`*_ops_t`) → `drivers/`
- Stateful reusable subsystems & portable third-party adapters → `middleware/` (RTOS-only stacks → `middleware/rtos/`)
- MCU-specific reusable low-level helpers → `bsp/mcu/<mcu>/`
- Board hardware facts & selectable domain modules → `bsp/boards/<board>/` behind `bsp/bsp*.h`
- Product firmware units (entry, policy, business logic) → `targets/<name>/`

### Standard Evolution Paths
- **PCB Revision**: Add `bsp/boards/<board>/revs/rev_X_Y.h` and switch via `-DBOARD_REV=X_Y` (never duplicate a board directory).
- **New Board on Existing MCU**: Add `bsp/boards/<new_board>/` (`memory_map.cmake`, `revs/`, `board_core.c`, domain modules) and include the existing `bsp/mcu/<mcu>/mcu.cmake`.
- **New MCU Family**: Add `bsp/mcu/<new_mcu>/` and a read-only SDK submodule in `third_party/`; `targets/`, `middleware/`, `core/`, and `drivers/` remain untouched.
- **New Firmware Target (`app2`, factory test, etc.)**: Add `targets/<name>/target.cmake` + sources, add one `keel_mem_define_slot(...)` line to `memory_map.cmake`, and add a short preset in `CMakePresets.json`.
- **Baremetal ↔ FreeRTOS**: Switch `-DKEEL_OSAL_BACKEND=freertos` on an RTOS-allowed target; Zone A layers remain untouched.
- **Detaching Reference Demos (`demo_*`)**: Remove `demo_at_start_l021*` presets from `CMakePresets.json` (keeping `bsp/boards/demo_at_start_l021/` and `bsp/mcu/demo_at32l021/` as non-compiled porting exemplars). For pure single-firmware products, delete `targets/boot/` and multi-firmware presets.

### Mandatory Automated Gates
1. **`python3 tools/check.py ci`**: Full verification gate (superset of `all`): BARR-C:2018 formatting, strict horizontal/vertical `#include` DAG boundaries, parallel `clang-tidy` (`-j`), `-DENABLE_WERROR=ON` builds for every eligible preset, host simulation runs, and all unit, ABI golden-byte, concurrency, and bootloader lifecycle `ctest` suites.
2. **Fast local checks**: `python3 tools/check.py arch` (<100 ms DAG boundary check), `python3 tools/check.py lint --preset <name>`, and `python3 tools/check.py all`.
3. **`third_party/` Immutability**: External headers are included as `SYSTEM` and vendor sources are never modified in place.
