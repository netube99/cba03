# keel — MCU Software Development Framework

A restrained, vendor- and OS-decoupled C17 firmware architecture with 5-layer flat unidirectional layering (`app/` → `middleware/` → `drivers/` → `core/` + orthogonal `bsp/`, no global `hal/` layer — reusable drivers use self-contained `*_ops_t` dependency inversion) and dual-target, dual-OSAL verification:

- `host_sim`: Native host simulation target (baremetal OSAL, architecture decoupling gate)
- `host_sim_freertos`: Native host simulation running **FreeRTOS-Kernel V11.3.3 LTS** (POSIX port)
- `host_sim_asan`: Native host simulation with **AddressSanitizer + UndefinedBehaviorSanitizer**
- `at_start_l021`: Artery **AT-START-L021 V1.0** (`AT32L021C8T7`, Cortex-M0+ @ 80 MHz, baremetal)
- `at_start_l021_freertos`: Artery **AT-START-L021 V1.0** running **FreeRTOS-Kernel V11.3.3 LTS** (ARM_CM0 port, static allocation only)
- `at_start_l021_rtt`: Artery **AT-START-L021 V1.0** with dual diagnostic output (`KEEL_DIAG_BACKEND=both`: UART + SEGGER RTT)

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for layering invariants, 4-stage boot sequence, and evolution rules, and [docs/CODING_STYLE.md](docs/CODING_STYLE.md) for the BARR-C:2018 coding standard and static check gates.

## Prerequisites

- `cmake` (>= 3.21), `ninja`, `python3`
- Host compiler (`gcc` / `clang`) for `host_sim` / `host_sim_freertos`
- `arm-none-eabi-gcc` for `at_start_l021` / `at_start_l021_freertos`
- `clang-format` & `clang-tidy` for static checks (`tools/check.py`)
- `pyocd` with `third_party/packs/ArteryTek.AT32L021_DFP.2.0.9.pack` for CMSIS-DAP flashing

## Clone with Submodules

Third-party dependencies (`third_party/at32l021_sdk`, `third_party/freertos_kernel`, and `third_party/segger_rtt`) are managed as read-only Git submodules:

```bash
# Full clone (needed only if compiling the AT-START-L021 demo)
git clone --recursive <repo-url>

# Starting a new board project without downloading the L021 SDK:
git clone <repo-url>
# (Optional, for FreeRTOS / SEGGER RTT projects)
git submodule update --init third_party/freertos_kernel third_party/segger_rtt
```

## Build & Run

### 1. Host Simulation (`host_sim` & `host_sim_freertos`)
```bash
# Baremetal host simulation + unit tests
cmake --preset host_sim
cmake --build --preset host_sim
./build/host_sim_1_0/host_sim_rev1_0 --cycles=3
ctest --test-dir build/host_sim_1_0 --output-on-failure

# FreeRTOS LTS multi-task host simulation + concurrency unit tests
cmake --preset host_sim_freertos
cmake --build --preset host_sim_freertos
./build/host_sim_freertos_1_0/host_sim_rev1_0 --cycles=3
ctest --test-dir build/host_sim_freertos_1_0 --output-on-failure
```

### 2. AT-START-L021 V1.0 (`at_start_l021` & `at_start_l021_freertos`)
```bash
# Baremetal firmware
cmake --preset at_start_l021
cmake --build --preset at_start_l021

# FreeRTOS LTS firmware (zero dynamic heap, static allocation only)
cmake --preset at_start_l021_freertos
cmake --build --preset at_start_l021_freertos
```
Outputs are generated under `build/<preset>_1_0/` as `at_start_l021_rev1_0_<git_hash>.{elf,bin,hex,map}`.

You can also override `BOARD`, `BOARD_REV`, `KEEL_OSAL_BACKEND`, and `KEEL_DIAG_BACKEND` (`uart`, `rtt`, or `both`) directly:
```bash
cmake -B build/custom -G Ninja -DBOARD=at_start_l021 -DBOARD_REV=1_0 \
      -DKEEL_OSAL_BACKEND=freertos -DKEEL_DIAG_BACKEND=rtt \
      -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi-gcc.cmake -DCMAKE_BUILD_TYPE=MinSizeRel
cmake --build build/custom
```

### 3. Flash (`AT-START-L021 V1.0`)
```bash
cmake --build --preset at_start_l021 --target flash
# Or specify probe UID when multiple CMSIS-DAP probes are attached:
# cmake -B build/at_start_l021_1_0 -DPYOCD_PROBE_UID=<uid>
```

### 4. Coding Standard & Full CI Gates (BARR-C:2018)
```bash
# Format check + layered DAG boundary check + clang-tidy (all targets)
python3 tools/check.py all

# Full local CI gate (format, lint, -Werror builds for all presets, ctest)
python3 tools/check.py ci
```

### 5. Starting a Clean Product Project
Reference `bsp/boards/at_start_l021/` and `bsp/mcu/at32l021/` during initial BSP/MCU bring-up, then remove the demo targets following the cleanup checklist in [AGENTS.md](AGENTS.md).
