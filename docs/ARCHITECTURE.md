# Architecture & Evolution Guide

## 1. Design Philosophy

This firmware skeleton (`keel`) is governed by **Restrained Minimalism & Practical Quality** — achieving rock-solid embedded reliability through the **smallest necessary mechanism**, without global HAL bloat, heavy RTOS lock-in, or ceremonial tooling/compliance sprawl:

0. **Restraint Over Ceremony (Supreme Rule)**:
   - Every abstraction, build option, preset, and check must earn its keep by preventing a real hardware, concurrency, or coupling failure.
   - Prefer native compiler/linker guarantees (`-Werror`, `-Wstack-usage`, target-scoped CMake includes/macros, `keel_newlib_noheap`, `--gc-sections`) over custom Python wrapper frameworks, virtual boards, custom OTA binary patchers, or redundant budget scripts.
   - **Never** add features solely for "certification optics" or speculative future requirements; when a product genuinely needs a bootloader packer, external simulator, or compliance pack, add it in that product repository, not the universal starter skeleton.
1. **Libraries over Frameworks**: Vendor SDKs, CMSIS, and external packs live in `third_party/` as strictly read-only dependencies. Startup and control flow belong to this repository.
2. **Compile-Time over Run-Time**: No dynamic device trees, string device lookups, or `malloc` registries. Hardware topology and peripheral instances are bound via static descriptors and injected `ops` tables.
3. **No Global HAL — Self-Contained Driver `ops` (Dependency Inversion)**:
   - Rather than maintaining a universal `hal/` wrapper that lags behind MCU-specific features (DMA + IDLE ping-pong, EXTI triggers, low-power Stop modes, FOC timer/ADC chains), **each reusable driver under `drivers/` defines its own minimal `*_ops_t` callback contract** (following the FatFs / LittleFS / LVGL pattern).
   - `bsp/` implements hardware directly against the native vendor SDK and injects those callbacks into `drivers/` instances — zero extra translation layer, zero lowest-common-denominator loss, and `drivers/` files remain 100% standalone reusable assets.
4. **5-Layer Flat Unidirectional DAG**:
   ```text
   app/         ──┬──> bsp/bsp.h, bsp/bsp_*.h (hardware-free board contracts)
                  ├──> middleware/
                  ├──> drivers/
                  └──> core/

   middleware/  ──> drivers/, core/
   drivers/     ──> core/

   bsp/bsp*.h          ──> drivers/, core/
   bsp/boards/<board>/ ──> bsp/bsp*.h, drivers/, bsp/mcu/<mcu>/, core/
   bsp/mcu/<mcu>/      ──> core/, third_party/
   bsp/rtos/<rtos>/    ──> core/, third_party/
   ```
   - `core/` provides zero-hardware C17 primitives (`types.h`, `err.h`, `assert.h`, `log.h`, `ringbuf.h`, `fw_info.h`) plus passive runtime primitives (`osal.h`: critical section, tick, delay, mutex, semaphore; backed by `core/osal_port.h` hooks implemented in `bsp/mcu/<mcu>/` or `bsp/rtos/`).
   - `drivers/` implements chip-independent, **strictly passive** external/on-board device drivers (e.g., `led.h`/`led.c`), depending only on `core/` and their own injected `*_ops_t` callbacks. Drivers must **never** include vendor SDK or RTOS headers, nor spawn background tasks.
   - `middleware/` implements stateful, reusable software subsystems (e.g., thread-safe static KV store `kv.h`/`kv.c`, filesystems, protocol stacks), depending only on `drivers/` and `core/`. Portable standalone libraries under `third_party/<lib>/` (zero MCU/RTOS dependency) may be exposed to `middleware/` adapters via CMake `SYSTEM` include directories behind an opt-in CMake option, provided they compile and pass tests on `host_sim`.
   - **Two-Zone OS Boundary**:
     - **Zone A (Always OS-agnostic)**: `core/`, `drivers/`, and portable `middleware/*.{c,h}` must **never** `#include` any vendor SDK, RTOS (`FreeRTOS.h`), raw `third_party/...` path, or concrete `bsp/mcu/` / `bsp/boards/` / `bsp/rtos/` header.
     - **Zone B (RTOS-native in FreeRTOS projects)**: `app/` (and opt-in `middleware/rtos/` for active RTOS-only stacks such as 4G LTE AT/URC engines) may directly `#include` native FreeRTOS headers (`FreeRTOS.h`, `task.h`, `queue.h`, `event_groups.h`, `stream_buffer.h`, `timers.h`) when `KEEL_OSAL_BACKEND=freertos`, while remaining **strictly forbidden** from including any vendor SDK, `bsp/mcu/`, `bsp/boards/`, or raw `third_party/...` header.
     - Vendor-SDK-bundled or hardware-coupled stacks (e.g., vendor lwIP + EMAC drivers) belong in `bsp/boards/<board>/` or `bsp/mcu/<mcu>/` behind a narrow `bsp/bsp.h` (or board domain) contract.
   - `bsp/` is the sole hardware-aware boundary, split orthogonally into reusable MCU support (`bsp/mcu/<mcu>/`) and board assembly (`bsp/boards/<board>/` + `revs/`).
     - **Cohesive Board Domain Modules**: For board-specific hardware (power rails, relays, actuators, analog sensors, modem power/DMA ports), split `bsp/boards/<board>/` by functional domain (e.g., `bsp_power.c`, `bsp_actuator.c`, `bsp_sensor.c`, `bsp_modem_port.c`) rather than accumulating a catch-all `bsp_special.c` god-file.
5. **Flat Layout**: Each layer keeps `.h` and `.c` side-by-side without redundant `include/<mod>/` + `src/` nesting or per-module `CMakeLists.txt`. Headers are included via repository-root paths (e.g., `#include "core/log.h"`, `#include "core/osal.h"`, `#include "drivers/led.h"`, `#include "bsp/bsp.h"`).

## 2. Four-Stage Startup Sequence

`app_run()` enforces a deterministic 4-stage initialization sequence:

1. **Stage 1 (`bsp_stage1_early_init`)**: Clock tree, monotonic 1 ms timebase, early memory/watchdog setup.
2. **Stage 2 (`bsp_stage2_diag_init`)**: Diagnostic channel & `core/log.h` sink ready; logs embedded `fw_info_t` metadata.
3. **Stage 3 (`bsp_stage3_device_init`)**: Board/external devices (`drivers/` and board domain modules) initialized and self-checked.
4. **Stage 4 (`app_run` loop)**: Application state and periodic loop / scheduler start.

## 3. Build & Artifact Governance

- Every target isolates its build tree under `build/<board>_<rev>/`.
- **Target-Scoped Flags & Multi-Image Topology**: `board.cmake` exports a reusable `keel_board` library plus `keel_board_configure_executable()` rather than hardcoding a single `firmware` executable, enabling multi-image builds (e.g., Bootloader + App) on the same board. CPU ISA/ABI flags live in `keel_arch_flags` (`INTERFACE`), third-party board configs live in isolated `cfg/{sdk,freertos,rtt}/` directories, and vendor/RTOS macros are strictly target-scoped (zero global `add_compile_definitions`).
- **Reproducible Builds**: `-fmacro-prefix-map` and `-fdebug-prefix-map` strip host absolute paths from `__FILE__` and debug info; `cmake/fw_meta.cmake` injects `fw_meta_gen.h` (Board, PCB Rev, SemVer, Image Type, Git short hash, Dirty flag, Build type, strict UTC timestamp) into `core/fw_info.c` (explicitly aligned 132-byte read-only `fw_info_t` in `.fw_info`).
- Embedded targets produce standardized `<board>_rev<rev>[_<image>]_<hash>[-dirty].{elf,bin,hex,map}` artifacts plus a Berkeley size report.
- **Official Hardware & ISA Design Envelope**:
  - **Target ISA / ABI**: 32-bit C17 flat-address-space MCUs with `CHAR_BIT == 8` (e.g., ARM Cortex-M, RISC-V RV32, Infineon TriCore, Renesas RH850). Explicitly out of scope: 8-bit / segmented-memory MCUs (8051) and non-8-bit-`char` DSPs (e.g., 16-bit-`char` TI C2000).
  - **Memory footprint**: `>= 16 KB Flash / >= 4 KB RAM` (baremetal) and `>= 32 KB Flash / >= 8 KB RAM` (FreeRTOS).
- **Zero Code-Generator Backdoors**: Vendor GUI code-gen projects (CubeMX, Work Bench, SysConfig, MCUXpresso) belong strictly in untracked `tmp/`; only minimal distilled, BARR-C:2018-compliant setup code enters `bsp/`.

## 4. Long-Term Evolution Rules (Anti-Erosion)

### Capability Placement
- Zero-dependency language/runtime primitives (types, errors, assert, log, ringbuf, passive `osal`) -> `core/`
- Stateful, reusable software subsystems & third-party middleware adapters (e.g., `kv`, filesystems, protocol stacks) -> `middleware/` (depends only on `drivers/`, `core/`)
- Chip-independent reusable device drivers -> `drivers/` (self-contained `*_ops_t` contract; depends only on `core/`)
- MCU-specific reusable low-level helpers (clock tree, SysTick, DMA+IDLE UART, low-power modes) -> `bsp/mcu/<mcu>/` (internal to `bsp/`, never exposed as a global HAL)
- Board-specific hardware & device assembly -> cohesive domain modules under `bsp/boards/<board>/` behind clean hardware-free contracts in `bsp/bsp.h` (or board-domain headers)

### Hardware & OS Iteration
- **PCB Revision**: Never duplicate a board directory; add `bsp/boards/<board>/revs/rev_X_Y.h` and switch via `-DBOARD_REV=X_Y`.
- **New Board on Existing MCU**: Add `bsp/boards/<new_board>/` and include the existing `bsp/mcu/<mcu>/mcu.cmake`.
- **New MCU Family**: Add `bsp/mcu/<new_mcu>/` and place the vendor SDK in `third_party/` (read-only submodule); `app/`, `middleware/`, `core/`, and `drivers/` remain untouched.
- **Baremetal -> RTOS**: Select `-DKEEL_OSAL_BACKEND=freertos`. `core/`, `drivers/`, and portable `middleware/` remain untouched via passive `core/osal.h`; `app/` (and opt-in `middleware/rtos/`) may use native FreeRTOS APIs directly while still testing under `host_sim_freertos`.
- **Hard Real-Time ISR Priority Contract (Cortex-M3/M4F/M33)**:
  - Priority `0 .. (configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY - 1)`: Hard real-time ISRs (e.g., FOC PWM/ADC fast loop, hardware overcurrent) — **zero** FreeRTOS or `osal_*_from_isr` calls; communicate with slow tasks via lock-free double-buffering or `core/ringbuf.h`.
  - Priority `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY .. lowest`: RTOS-aware ISRs (DMA, UART, EMAC, DRDY) — may call `osal_sem_give_from_isr` or native FreeRTOS `FromISR` APIs.

### Automated Architectural Gates
1. `host_sim` and `host_sim_freertos` **must compile and run cleanly on every commit** with `-DENABLE_WERROR=ON` as automated zero-coupling and concurrency guardrails for `app/`, `middleware/`, `core/`, and `drivers/`.
2. `python3 tools/check.py all` **must pass with zero warnings/errors** (enforcing BARR-C:2018 formatting, `clang-tidy` static analysis, and unidirectional `#include` DAG isolation).
3. `third_party/` **must remain strictly read-only**; external headers are included as `SYSTEM`, and vendor sources are never formatted or patched in place.
