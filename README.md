# CBA03 FOC Firmware

Lightweight, baremetal Field-Oriented Control (FOC) firmware for the **CBA03 (CBL89)** robotic joint actuator (`Nations N32H473CE`, Cortex-M4F @ 240 MHz), built from scratch on the [keel](https://github.com/netube99/keel) embedded C17 skeleton.

## Highlights

- **Minimal & Deterministic**: Baremetal 40 kHz current loop (`ATIM1_UP_IRQHandler`) + 4 kHz cascaded velocity/position loop, zero dynamic heap (`keel_newlib_noheap`), ~25.7 KB Flash / ~10.8 KB RAM.
- **OpenBootloader-Compatible**: Linked at `0x08008000` (`SCB->VTOR = 0x08008000`), preserving the factory 32 KB CAN OpenBootloader (`0x08000000–0x08007FFF`), 16 KB config area, and 16 B SRAM handshake region.
- **Hardware-Agnostic Core & TDD**: All FOC math (`foc_math`), control loops (`foc_ctrl`), magnetic encoder logic (`kth7823`), and CAN protocol (`can_proto`) live in Zone A (`drivers/` & `middleware/`) with zero vendor SDK headers and full host unit tests + dynamic motor plant simulation under `host_sim` and `host_sim_asan` (ASan + UBSan).
- **Verified Hardware Bring-up**:
  - 24 MHz HSE → 240 MHz PLL (Flash 5 wait states + ICACHE + Prefetch)
  - 40 kHz center-aligned complementary PWM (`ATIM1`, 83.3 ns deadtime, peak `CNT=ARR` ADC trigger priming)
  - Low-side 3-shunt current sensing (`PGA1/2/3` diff gain 12 → `ADC1/2/3` injected, physical `ADC3=U / ADC2=V / ADC1=W` mapping + KCL high-duty reconstruction)
  - `KTH7823` 16-bit magnetic encoder over `SPI1 + DMA2` (7.5 MHz, Mode 3)
  - `FDCAN2` Classic CAN 1 Mbit/s (`PB6`/`PB7`, 80% sample point, Bus-Off auto-recovery)
  - Automatic low-voltage alignment (`ALIGN`) detecting pole pairs, encoder direction, and electrical zero offset

## Repository Layout

```text
app/                Application loop: 40 kHz FOC callback + CAN command/telemetry
bsp/
  bsp.h             Hardware-free board & motor contract
  mcu/n32h473/      N32H473 clock (240 MHz), SysTick, USART3, OSAL port
  boards/cba03/     CBA03 BSP (FDCAN2, SPI1+DMA2, PGA/ADC+DMA1, ATIM1, HardFault)
  boards/host_sim/  Host simulation stubs
core/               keel C17 primitives (types, err, assert, log, ringbuf, osal)
drivers/            Passive drivers (kth7823 magnetic encoder, led)
middleware/         foc_math, foc_ctrl, can_proto, kv
tests/              Host unit tests & closed-loop dynamic motor simulation
third_party/        Read-only official N32H47x_48x SDK v1.0.0 & CMSIS DFP pack
tools/              keel check.py (format, arch-boundary, clang-tidy, CI matrix)
```

Hardware reverse-engineering reference: [CBA03_硬件倒推参考手册.md](./CBA03_硬件倒推参考手册.md).

## Build, Test & Flash

### Prerequisites

- `arm-none-eabi-gcc`, `cmake` (>= 3.21), `ninja`, `python3`, `clang-format`, `clang-tidy`
- `pyocd` (for CMSIS-DAP SWD flashing at 250 kHz)

### Run All Checks & Host Unit Tests

```bash
# Format check + layered DAG boundary + clang-tidy (host_sim & cba03)
python3 tools/check.py all

# Full CI matrix (-DENABLE_WERROR=ON): host_sim, host_sim_asan, cba03
python3 tools/check.py ci
```

### Build & Flash CBA03

```bash
cmake --preset cba03
cmake --build --preset cba03

# Flash via CMSIS-DAP @ 250 kHz (sector erase at 0x08008000, preserves OpenBootloader)
cmake --build --preset cba03 --target flash
```

## CAN Protocol (Classic CAN, 1 Mbit/s, Standard 11-bit ID)

### Host → CBA03 Command (`0x100`, 8 bytes)

| Byte | Type | Field | Description |
| :--- | :--- | :--- | :--- |
| `0` | `uint8` | `opcode` | `0=IDLE`, `1=CLEAR_FAULT`, `2=ALIGN`, `3=OPENLOOP`, `4=CURRENT`, `5=VELOCITY`, `6=POSITION` |
| `1` | `uint8` | `flags` | Reserved (`0`) |
| `2..5` | `float32` (LE) | `param0` | Target `Iq` [A] / `vel` [rad/s] / `pos` [rad] / openloop `Vq` [V] |
| `6..7` | `int16` (LE) | `param1` | Secondary parameter in milli-units (e.g. openloop `Vd` [mV]) |

### CBA03 → Host Telemetry

- **`0x200` (`TLM0`, 50 Hz)**: `mode (u8)`, `fault_mask (u8)`, `vbus_mv (u16)`, `iq_ma (i16)`, `vel_0p01_rad_s (i16)`
- **`0x201` (`TLM1`, 50 Hz)**: `mech_pos_rad (f32)`, `enc_raw (u16)`, `id_ma (i16)`
- **`0x202` (`DIAG`, 10 Hz)**: `ia_ma (i16)`, `ib_ma (i16)`, `ic_ma (i16)`, `isr_cnt_shr8 (u16)`

Fault bitmask: `0x01` overvoltage (`> 60 V`), `0x02` undervoltage (`< 10 V`), `0x04` overcurrent (`> 15 A`), `0x08` not calibrated (run `ALIGN` before closed-loop modes).

## License

See [LICENSE](./LICENSE). Vendor SDK files under `third_party/` retain their respective licenses.
