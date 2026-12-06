# CBA03 FOC Firmware

Lightweight, baremetal Field-Oriented Control (FOC) firmware for the **CBA03 (CBL89)** robotic joint actuator (`Nations N32H473CE`, Cortex-M4F @ 240 MHz), built from scratch on the [keel](https://github.com/netube99/keel) embedded C17 skeleton.

## Highlights

- **Minimal & Deterministic**: Baremetal 40 kHz current loop (`ATIM1_UP_IRQHandler`) + 4 kHz cascaded velocity/position loop, zero dynamic heap (`keel_newlib_noheap`), ~26.6 KB Flash / ~10.8 KB RAM.
- **Direct Boot (`0x08000000`)**: Linked directly at Flash start (`0x08000000`, 512 KB Flash / 144 KB RAM, `SCB->VTOR = 0x08000000`) with zero bootloader offset or startup delay.
- **Industry-Standard ODrive CANSimple over CAN FD (1M / 5M BRS)**:
  - Hardware `FDCAN2` (`PB6`/`PB7`, 40 MHz kernel clock) running **ISO 11898-1:2015 CAN FD** at **1 Mbit/s nominal / 5 Mbit/s data (BRS)** with TX Delay Compensation (`TDC = 5`).
  - Compatible with open-source SocketCAN GUIs and ecosystems (**SavvyCAN**, **PlotJuggler**, **Foxglove**, **ROS 2 `odrive_ros2_control`**, **`python-can` / `cantools`**) using the included [docs/cba03_cansimple.dbc](./docs/cba03_cansimple.dbc).
- **Hardware-Agnostic Core & TDD**: All FOC math (`foc_math`), control loops (`foc_ctrl`), magnetic encoder logic (`kth7823`), and CANSimple protocol (`can_proto`) live in Zone A (`drivers/` & `middleware/`) with zero vendor SDK headers and full host unit tests + dynamic motor plant simulation under `host_sim` and `host_sim_asan` (ASan + UBSan).
- **Verified Hardware Bring-up**:
  - 24 MHz HSE → 240 MHz PLL (Flash 5 wait states + ICACHE + Prefetch)
  - 40 kHz center-aligned complementary PWM (`ATIM1`, 83.3 ns deadtime, peak `CNT=ARR` ADC trigger priming)
  - Low-side 3-shunt current sensing (`PGA1/2/3` diff gain 12 → `ADC1/2/3` injected, physical `ADC3=U / ADC2=V / ADC1=W` mapping + KCL high-duty reconstruction)
  - `KTH7823` 16-bit magnetic encoder over `SPI1 + DMA2` (7.5 MHz, Mode 3)
  - Automatic low-voltage calibration (`FULL_CALIBRATION_SEQUENCE`) detecting pole pairs, encoder direction, and electrical zero offset

## Repository Layout

```text
app/                Application loop: 40 kHz FOC callback + ODrive CANSimple FD handler
bsp/
  bsp.h             Hardware-free board & motor/CAN contract
  mcu/n32h473/      N32H473 clock (240 MHz), SysTick, USART3, OSAL port
  boards/cba03/     CBA03 BSP (FDCAN2 FD+BRS, SPI1+DMA2, PGA/ADC+DMA1, ATIM1, HardFault)
  boards/host_sim/  Host simulation stubs
core/               keel C17 primitives (types, err, assert, log, ringbuf, osal)
docs/               Architecture, BARR-C style guide, and cba03_cansimple.dbc
drivers/            Passive drivers (kth7823 magnetic encoder, led)
middleware/         foc_math, foc_ctrl, can_proto (ODrive CANSimple), kv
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

# Flash directly to 0x08000000 via CMSIS-DAP @ 250 kHz
cmake --build --preset cba03 --target flash
```

## ODrive CANSimple over CAN FD (1M / 5M BRS)

- **Bus settings**: ISO CAN FD, `1 Mbit/s` nominal (80% SP), `5 Mbit/s` data with BRS (75% SP, TDC enabled).
- **SocketCAN bring-up** (e.g. CANable 2.0 `gs_usb`):
  ```bash
  sudo ip link set can0 type can bitrate 1000000 dbitrate 5000000 fd on
  sudo ip link set can0 up
  ```
- **Standard 11-bit ID**: `arb_id = (node_id << 5) | cmd_id` (default `node_id = 0`).
- **DBC file for GUIs**: load [docs/cba03_cansimple.dbc](./docs/cba03_cansimple.dbc) in **SavvyCAN**, **PlotJuggler**, **Foxglove**, or `cantools`.

| Cmd ID | Name | Dir | Payload (Little-Endian) |
| :--- | :--- | :--- | :--- |
| `0x001` | `Heartbeat` | TX (10 Hz) | `axis_error (u32)`, `axis_state (u8)`, `flags (u8)` |
| `0x002` | `Estop` | RX | Immediate transition to `IDLE` |
| `0x007` | `Set_Axis_State` | RX | `requested_state (u32)`: `1=IDLE`, `3/7=CALIB`, `8=CLOSED_LOOP` |
| `0x009` | `Get_Encoder_Estimates` | TX (50 Hz) / Query | `pos_estimate (f32, rev)`, `vel_estimate (f32, rev/s)` |
| `0x00B` | `Set_Controller_Mode` | RX | `control_mode (u32: 1=TORQUE, 2=VEL, 3=POS)`, `input_mode (u32: 1)` |
| `0x00C` | `Set_Input_Pos` | RX | `pos (f32, rev)`, `vel_ff (i16, 0.001 rev/s)`, `torque_ff (i16, 0.001 Nm)` |
| `0x00D` | `Set_Input_Vel` | RX | `vel (f32, rev/s)`, `torque_ff (f32, Nm)` |
| `0x00E` | `Set_Input_Torque` | RX | `torque (f32, Nm)` |
| `0x00F` | `Set_Limits` | RX | `vel_limit (f32, rev/s)`, `current_limit (f32, A)` |
| `0x014` | `Get_Iq` | TX (50 Hz) / Query | `iq_setpoint (f32, A)`, `iq_measured (f32, A)` |
| `0x017` | `Get_Bus_Voltage_Current` | TX (10 Hz) / Query | `bus_voltage (f32, V)`, `bus_current (f32, A)` |
| `0x018` | `Clear_Errors` | RX | Clear latched fault flags |
| `0x01C` | `Get_Torques` | Query | `torque_target (f32, Nm)`, `torque_estimate (f32, Nm)` |

## License

See [LICENSE](./LICENSE). Vendor SDK files under `third_party/` retain their respective licenses.
