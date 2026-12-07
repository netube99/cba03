# CBA03 FOC 驱动固件

面向 **CBA03（驱动板 CBL89）** 关节模组的极简裸机 FOC 固件（主控国民技术 `N32H473CE`，Cortex-M4F @ 240 MHz），基于 [keel](https://github.com/netube99/keel) 嵌入式 C17 工程骨架从零构建。

## 核心特性

- **极简与确定性**：纯裸机 40 kHz 电流环（`ATIM1_UP_IRQHandler`）+ 4 kHz 级联速度/位置环，零动态堆（`keel_newlib_noheap`），仅占约 **27 KB Flash / 10.8 KB RAM**。
- **零偏移直接启动（`0x08000000`）**：无视原厂 Bootloader 偏移，直接链接并烧录至 Flash 起始地址 `0x08000000`（完整 512 KB Flash / 144 KB RAM，`SCB->VTOR = 0x08000000`），上电即刻运行。
- **通用 CAN FD 控制协议（ODrive CANSimple over CAN FD 1M/5M BRS）**：
  - `FDCAN2`（`PB6`/`PB7`，40 MHz 内核时钟）工作在 **ISO 11898-1:2015 CAN FD** 模式：**1 Mbit/s 仲裁域 + 5 Mbit/s 数据域（BRS）** 并启用发送延迟补偿（`TDC = 5`）。
  - 兼容主流开源上位机与机器人生态（**SavvyCAN**、**PlotJuggler**、**Foxglove**、**ROS 2 `odrive_ros2_control`**、**`python-can` / `cantools`**），附带标准 DBC 文件 [docs/cba03_cansimple.dbc](./docs/cba03_cansimple.dbc)。
- **硬件无关算法层与 TDD**：FOC 数学（`foc_math`）、闭环控制器（`foc_ctrl`）、双磁编与韦尼尔多圈解算（`kth7823`）、CANSimple 协议（`can_proto`）全部隔离在 Zone A，无任何厂商 SDK 依赖，并在 `host_sim` 与 `host_sim_asan`（ASan + UBSan）下通过完整单元测试与动态电机闭环仿真。
- **已验证实板硬件链路**：
  - 24 MHz HSE → 240 MHz PLL（Flash 5 等待周期 + ICACHE + Prefetch）
  - `ATIM1` 40 kHz 中心对齐互补 PWM（83.3 ns 死区，`REPCNT=0→UG→REPCNT=1` 峰值下管中点触发）
  - 低边三分流采样（片内差分 `PGA1/2/3` 增益 12 → `ADC1/2/3` 注入组，`ADC3=U / ADC2=V / ADC1=W` 物理相序 + 高占空比 KCL 重建）
  - `SPI1 + DMA2` 双 `KTH7823` 16-bit 磁编码器（7.5 MHz Mode 3，主编 `PA15` + 副编 `PD1`，实测 30:27 韦尼尔齿比 `-1.11109`）
  - 上电自动标定（`FULL_CALIBRATION_SEQUENCE`）：自动识别极对数、编码器方向与电角度零点

## 目录结构

```text
app/                应用层：40 kHz FOC 回调与 ODrive CANSimple FD 指令/遥测
bsp/
  bsp.h             硬件无关基础板级契约（含 ISA 中性故障结构与急停弱钩子）
  bsp_motor.h       硬件无关电机与 CAN FD 领域契约
  mcu/common/       Cortex-M 通用运行时（OSAL、SysTick、HardFault/.noinit、DWT）
  mcu/n32h473/      N32H473 时钟（240 MHz）与 USART3 移植
  boards/cba03/     CBA03 板级驱动（FDCAN2 FD+BRS、SPI1+DMA2、PGA/ADC+DMA1、ATIM1）
  boards/host_sim/  宿主机仿真桩
core/               keel C17 基础原语（types、err、assert、log、ringbuf、osal）
docs/               架构规范、BARR-C:2018 编码规范与 cba03_cansimple.dbc
drivers/            被动式外设驱动（kth7823 双磁编与韦尼尔解算、led）
middleware/         foc_math、foc_ctrl、can_proto（ODrive CANSimple）、kv
tests/              宿主机单元测试与闭环电机动力学仿真
third_party/        只读官方 N32H47x_48x SDK v1.0.0 与 CMSIS DFP 包
tools/              keel check.py 与零依赖网页控制台（cansimple_web）
```

硬件倒推参考文档：[CBA03_硬件倒推参考手册.md](./CBA03_硬件倒推参考手册.md)。

## 构建、测试与烧录

### 环境依赖

- `arm-none-eabi-gcc`、`cmake`（≥ 3.21）、`ninja`、`python3`、`clang-format`、`clang-tidy`
- `pyocd`（用于 CMSIS-DAP 250 kHz SWD 烧录）

### 运行全量检查与宿主机单元测试

```bash
# 代码格式 + 分层 DAG 边界 + clang-tidy（覆盖 host_sim 与 cba03）
python3 tools/check.py all

# 完整 CI 矩阵（-DENABLE_WERROR=ON）：host_sim、host_sim_asan、cba03
python3 tools/check.py ci
```

### 编译并烧录至 CBA03

```bash
cmake --preset cba03
cmake --build --preset cba03

# 通过 CMSIS-DAP @ 250 kHz 直接烧录至 0x08000000
cmake --build --preset cba03 --target flash
```

## ODrive CANSimple over CAN FD 协议（1M / 5M BRS）

- **总线参数**：ISO CAN FD，仲裁域 `1 Mbit/s`（80% 采样点），数据域 `5 Mbit/s` BRS（75% 采样点，启用 TDC）。
- **Linux SocketCAN 启动示例**（CANable 2.0 `gs_usb`）：
  ```bash
  sudo ip link set can0 type can bitrate 1000000 dbitrate 5000000 fd on
  sudo ip link set can0 up
  ```
- **标准 11-bit ID**：`arb_id = (node_id << 5) | cmd_id`（默认 `node_id = 0`）。
- **上位机 DBC**：将 [docs/cba03_cansimple.dbc](./docs/cba03_cansimple.dbc) 导入 **SavvyCAN**、**PlotJuggler**、**Foxglove** 或 `cantools` 即可直接解码波形并下发控制指令。

| Cmd ID | 报文名 | 方向 | 负载格式（小端序） |
| :--- | :--- | :--- | :--- |
| `0x001` | `Heartbeat` | TX (10 Hz) | `axis_error (u32)`，`axis_state (u8)`，`flags (u8, bit0=已标定)` |
| `0x002` | `Estop` | RX | 立即急停进入 `IDLE`（关断 PWM） |
| `0x007` | `Set_Axis_State` | RX | `requested_state (u32)`：`1=IDLE`，`3/7=自动标定`，`8=闭环运行` |
| `0x009` | `Get_Encoder_Estimates` | TX (50 Hz) / 查询 | `pos_estimate (f32, 圈)`，`vel_estimate (f32, 圈/秒)` |
| `0x00A` | `Get_Encoder_Count` | TX (10 Hz) / 查询 | `shadow_count (i32, 主编原始值)`，`count_in_cpr (i32, 副编原始值)` |
| `0x00B` | `Set_Controller_Mode` | RX | `control_mode (u32: 1=力矩, 2=速度, 3=位置)`，`input_mode (u32: 1)` |
| `0x00C` | `Set_Input_Pos` | RX | `pos (f32, 圈)`，`vel_ff (i16, 0.001 圈/秒)`，`torque_ff (i16, 0.001 Nm)` |
| `0x00D` | `Set_Input_Vel` | RX | `vel (f32, 圈/秒)`，`torque_ff (f32, Nm)` |
| `0x00E` | `Set_Input_Torque` | RX | `torque (f32, Nm)` |
| `0x00F` | `Set_Limits` | RX | `vel_limit (f32, 圈/秒)`，`current_limit (f32, A)` |
| `0x014` | `Get_Iq` | TX (50 Hz) / 查询 | `iq_setpoint (f32, A)`，`iq_measured (f32, A)` |
| `0x017` | `Get_Bus_Voltage_Current` | TX (10 Hz) / 查询 | `bus_voltage (f32, V)`，`bus_current (f32, A)` |
| `0x018` | `Clear_Errors` | RX | 清除锁存故障标志 |
| `0x01C` | `Get_Torques` | 查询 | `torque_target (f32, Nm)`，`torque_estimate (f32, Nm)` |

### 网页控制台（零依赖）

内置零第三方依赖的 Python SocketCAN FD 网页控制台（[tools/cansimple_web/](./tools/cansimple_web/)），支持状态机与标定引导、转子/输出轴（9:1）双坐标系控制、动态激励发生器、多通道独立量程示波器与 CSV 导出、30:27 韦尼尔双磁编监视、CAN 报文监控及原始帧调试：

```bash
# 连接实际 SocketCAN 接口（默认监听 0.0.0.0:8785）
python3 tools/cansimple_web/server.py --iface can0

# 无硬件启动内置物理仿真模式
python3 tools/cansimple_web/server.py --mock
```

## 实机测试指标（24 V 台架）

- **转速跟踪**：空载平滑调速至 **200 RPM 输出轴（1800 RPM 转子，30 rev/s）**，运行电流约 `0.28–0.42 A`，母线电压稳定 `24.2 V`，零故障。
- **定位精度**：闭环位置阶跃与回零实测稳态误差 `0.002 rev` 转子角（输出轴约 `0.08°`）。
- **双编码器多圈捕获**：连续转动超过 10 圈转子，主/副编码器实测齿比 `-1.11109`（理论 `-30/27 = -1.11111`，误差 `< 0.002%`），±4 圈韦尼尔窗口内 100% 准确恢复圈数。

## 许可证

详见 [LICENSE](./LICENSE)。`third_party/` 目录下的芯片原厂 SDK 与 DFP 包保留其各自原始许可证。
