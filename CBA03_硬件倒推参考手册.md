# 守护兽 CBA03（驱动板 CBL89）硬件设计倒推参考手册

> **文档目的**：本文档通过对开源固件 [robot_mc](https://github.com/cyberbeast0829/robot_mc) 源码（`N32H473CE` 移植版）及官方手册 [守护兽CBA03手册（开源版）.md](./守护兽CBA03手册（开源版）.md) 进行系统级逆向分析，还原 CBA03 关节模组驱动板（板卡代号 **CBL89**）的全部核心硬件连接、时钟树、模拟前端、功率级拓扑、编码器接口、存储布局与电机本体参数，作为**从零开发全新 FOC 控制固件**的权威硬件参考。
>
> **验证说明**：文中的所有引脚编号、复用功能（AF）、外设寄存器配置、分压/放大系数及物理极性，均直接交叉核对自 `Core/Inc/hw_config.h`、`Core/Src/{main,tim,adc,pga,spi,can,gpio,usart,usb,foc,fsm,position_sensor,preference_writer,system_n32h47x_48x}.c`、`Drivers/` SDK 头文件、`N32H473CE_FLASH.ld`、`params.json` 与 `docs/DEV.md` 台架实测记录。对于无法仅从代码 100% 确定具体芯片料号的外部模拟/功率器件（如具体 MOSFET/半桥驱动 IC 型号、NTC 实板阻值偏差），文中均明确标注了推导依据与实板验证方法。

---

## 目录

1. [硬件架构总览与关键特性](#1-硬件架构总览与关键特性)
2. [主控 MCU、时钟树与存储空间布局](#2-主控-mcu时钟树与存储空间布局)
3. [MCU 全引脚分配与复用映射表](#3-mcu-全引脚分配与复用映射表)
4. [三相功率级、PWM 时序与极性倒推](#4-三相功率级pwm-时序与极性倒推)
5. [模拟采样链路（相电流、母线电压、温度）](#5-模拟采样链路相电流母线电压温度)
6. [双磁编码器子系统（KTH7823 + 韦尼尔双齿轮）](#6-双磁编码器子系统kth7823--韦尼尔双齿轮)
7. [通信与调试接口（CAN FD / USB / USART / SWD）](#7-通信与调试接口can-fd--usb--usart--swd)
8. [CBA03 电机本体与机械传动实测参数](#8-cba03-电机本体与机械传动实测参数)
9. [全新 FOC 固件开发硬件避坑清单（必读）](#9-全新-foc-固件开发硬件避坑清单必读)

---

## 1. 硬件架构总览与关键特性

### 1.1 系统框图（由代码逆向还原）

```mermaid
flowchart LR
    PWR["外部直流电源\n24~48V 推荐 (<72V)\n无防反接 / 无制动电阻 / 无母线分流器"] --> INV["三相全桥功率级\n3x 半桥驱动 (无DRV8323/无EN脚)\n高边/低边均为高电平有效"]
    PWR --> VDIV["VBUS 分压网络\n90.9kΩ / 3.01kΩ\n(满量程 102.96V)"]
    VDIV -->|"PE7 (ADC3_CH4)"| MCU

    subgraph MCU["主控 MCU: Nations N32H473CE (Cortex-M4F, 240 MHz, 24 MHz HSE)"]
        ATIM1["ATIM1 (240 MHz)\n40 kHz 中心对齐 PWM1\n死区 20 tick (83.3 ns)"]
        PGA["片内差分 PGA1/2/3\n实际差分增益 = 12\n(24_DIFF_48, code 6)"]
        ADC["ADC1/2/3 (30 MHz)\n注入组: ATIM1_TRGO 峰值触发\n规则组: DMA1 循环搬运"]
        SPI1["SPI1 (7.5 MHz, Mode 3)\n+ DMA2_CH1/CH2"]
        FDCAN2["FDCAN2 (40 MHz 内核)\nClassic 1M / FD 2M/4M/5M"]
        USBFS["USB 2.0 FS (48 MHz)\n仅预留焊点"]
        USART3["USART3 (115200 8N1)"]
    end

    ATIM1 -->|"PA8/PA9/PA10 (GHS U/V/W)\nPB13/PB14/PB15 (GLS U/V/W)"| INV
    INV -->|"低边 3x 5mΩ 分流电阻\n⚠ 物理桥臂1->PGA3, 桥臂3->PGA1"| PGA
    PGA -->|"内部直连 CH1 差分"| ADC

    NTC_MOS["板载 MOS NTC (高边NTC)"] -->|"PA7 (ADC2_CH2)"| ADC
    NTC_MOT["电机绕组 NTC (低边NTC)"] -->|"PE8 (ADC3_CH6)"| ADC

    SPI1 <-->|"PB3/4/5 + CS PA15"| ENC1["主编码器 KTH7823\n16-bit (转子轴, 30齿)"]
    SPI1 <-->|"PB3/4/5 + CS PD1"| ENC2["副编码器 KTH7823\n16-bit (副齿轮, 27齿, 反向)"]

    FDCAN2 <-->|"PB6 TX / PB7 RX"| CAN_PHY["CAN FD 收发器\n板载固定 120Ω 终端电阻"]
```

### 1.2 核心硬件特征与缺失项（对比 ODrive / Ben Katz 原版）

| 硬件维度 | CBA03 (CBL89) 实际情况 | 对自研 FOC 固件的直接影响 |
| :--- | :--- | :--- |
| **驱动板形态** | 直径 41 mm 圆形板，100 W 级关节模组专用，固件上报硬件版本 `4.2.89`（旧版为 `1.0.0`） | 散热面积有限，连续/峰值电流需严格温控与限幅 |
| **栅极驱动芯片** | **无 DRV8323，无 SPI 配置口，无独立 `EN` 使能脚**；6 路 PWM 直接由 MCU 驱动半桥驱动器 | 功率级使能/关断**完全依赖 `ATIM1->BKDT` 的 `MOEN` 位**；`AOEN` 必须保持为 0 |
| **相电流采样** | **低边三分流电阻（3 × 5 mΩ）** → MCU 片内差分 PGA（增益 12）→ ADC1/2/3 注入组 | 必须在 **PWM 峰值（下管导通窗口中点）** 采样；高调制比时需按 KCL 用两相重建窗口不足相 |
| **硬件过流比较器** | 源码**未启用**片内 COMP 硬件刹车（仅开启了 `ATIM1` Break 使能位） | 过流保护依赖 40 kHz 周期软件检测；需确保过流阈值低于 PGA/ADC 饱和点（±27.5 A） |
| **直流母线分流器** | **无** | 母线电流 $I_{\text{bus}}$ 只能通过 $P_{\text{elec}}/V_{\text{bus}}$ 估算，不可用作硬过流保护 |
| **制动电阻电路** | **无**（旧板 `RM_EN` 引脚 PB14 已被复用为 `GLS_V`） | 减速回馈能量直接灌入电源母线，必须做好母线过压保护（OV） |
| **电源防反接** | **无** | 接反直接烧板；上电禁止带电插拔或单极空开 |
| **USB 接口** | 出货板**无 USB 物理插座**，仅预留 `PA11/PA12` 焊点 | 常规调试与 OTA 升级需走 CAN 总线 |
| **CAN 终端电阻** | 板载**固定 120 Ω**，无 GPIO 开关 | 不可软件切离；多节点组网时需注意总线等效阻抗 |
| **双编码器** | 两颗同型号 **KTH7823**（16-bit 磁编）共用 `SPI1`，独立片选 `PA15`/`PD1` | 主编进 40 kHz 实时环；副编仅在上电/标定时低速读取以恢复多圈绝对位置 |

### 1.3 外部连接器型号与线序（来自官方手册）

| 接口 | 板端连接器型号 | 线端配套型号 | 线序 / 说明 |
| :--- | :--- | :--- | :--- |
| **电源 + CAN (4+2)** | `A2006WR-2x3P` | `HC-PHD-2*3Y` | 4 针电源（正负极，无防反接）+ 2 针 CAN (`CAN_H`, `CAN_L`) |
| **3-Pin 辅助端子** | `X0800WRS-03HF-LPV01` | `X0800HI-03-NOHF`（XKB 星坤） | 串口/辅助信号引出（具体对应焊盘需万用表通断复测） |
| **SWD 调试焊盘** | 4-Pin 焊盘 | — | 线序：**`3.3V` / `SWDCLK` / `GND` / `SWDIO`** |

---

## 2. 主控 MCU、时钟树与存储空间布局

### 2.1 MCU 型号与内核配置

| 项目 | 参数 | 源码依据 |
| :--- | :--- | :--- |
| **芯片型号** | 国民技术 **N32H473CE** | `Makefile`, `Keil/mit_h473.uvprojx` |
| **内核与 FPU** | ARM Cortex-M4F，单精度硬件浮点（`-mcpu=cortex-m4 -mfpu=fpv4-sp-d16 -mfloat-abi=hard`） | `Makefile:63-66` |
| **编译宏定义** | `N32H473`, `ARM_MATH_CM4`, `HSE_VALUE=24000000`, `__FPU_PRESENT=1` | `Makefile:68-72` |
| **Flash 容量与页大小** | **512 KB**（`0x08000000`–`0x0807FFFF`），统一 **8 KB 页**（`0x2000`），**64-bit 双字编程** | `N32H473CE_FLASH.ld`, `preference_writer.c` |
| **SRAM 容量** | **144 KB**（`0x20000000`–`0x20023FFF`） | `N32H473CE_FLASH.ld:1` |
| **芯片唯一 ID (UID)** | 96-bit（SDK `GetUID()` 兼容老片 `0x1FFFF270` 与新片 `0x1FFFC760` 两种基址） | `Core/Src/main.c:712-724` |
| **系统启动电压监测** | `PWR` PVD 设定为 `STARTUP_VOLT_1V78` | `system_n32h47x_48x.c:284` |

> **关于 Flash 取指性能的重要实测结论**（`docs/DEV.md`）：240 MHz 下 Flash 需要 **5 个等待周期（`FLASH_LATENCY_5`）**，必须**同时开启 `ICACHE` 和 `Prefetch Buffer`**（`FLASH->AC |= FLASH_AC_ICAHEN | FLASH_AC_PRFTBFEN`）。实测表明将 ISR 热路径代码搬到 SRAM（`.ramfunc`）反而更慢（总周期从 4583 涨到 5129），因为取指与数据访问争抢同一条 SRAM 总线；因此新固件应直接留在 Flash 中执行并开启 ICACHE + Prefetch。

### 2.2 完整时钟树配置

外部晶振为 **24 MHz HSE**（无外部 32.768 kHz LSE）。

| 时钟域 | 源与分频/倍频链路 | 目标频率 | 用途 | 源码依据 |
| :--- | :--- | :--- | :--- | :--- |
| **HSE** | 外部无源/有源晶振 | **24 MHz** | 主时钟源、ADC 1M 时钟源 | `Makefile:71`, `main.c:736` |
| **PLLCLK** | `HSE / 4 × 40 / 1` | **240 MHz** | SYSCLK、FDCAN、USB 时钟源 | `main.c:751` |
| **SYSCLK / HCLK** | `PLLCLK / 1` | **240 MHz** | CPU、DWT、DMA、ATIM1 | `main.c:745` |
| **PCLK2 (APB2)** | `HCLK / 2` | **120 MHz** | `SPI1`、`PGA`、`AFIO` | `main.c:747` |
| **PCLK1 (APB1)** | `HCLK / 4` | **60 MHz** | `USART3`、`FDCAN2` APB、`USBFS` APB | `main.c:749` |
| **ATIM1_CLK** | `RCC_ATIM_CLKSRC_SYSCLK` | **240 MHz** | 40 kHz 中心对齐 PWM（`ARR=3000`） | `tim.c:73` |
| **ADC 工作时钟** | `AHB / 8`（`ADC_CTRL3_CKMOD_AHB`） | **30 MHz** | ADC1/2/3 采样与转换 | `adc.c:34` |
| **ADC 1M 时钟** | `HSE / 24` | **1 MHz** | ADC 内部校准/模拟偏置时序 | `adc.c:35` |
| **FDCAN 内核时钟** | `PLLCLK / 6` | **40 MHz** | FDCAN2 位时序发生器 | `can.c:78-79` |
| **USB FS 时钟** | `PLLCLK / 5` | **48 MHz** | USB 2.0 Full Speed PHY | `usb.c:63-65` |
| **SPI1 SCK** | `PCLK2 / 16` | **7.5 MHz** | 双 KTH7823 磁编码器通信 | `spi.c:38` |
| **IWDG** | `LSI (~32 kHz, 17~47 kHz) / 32` | **~1 kHz** | 独立看门狗（`RELV=4000` → ~4 s） | `main.c:345-346` |

### 2.3 Flash 与 SRAM 分区布局（与出厂 OpenBootloader 兼容）

如果你希望保留板载的 **OpenBootloader**（以便直接通过 CAN OTA 刷写自己的全新 FOC 固件，无需拆机接 SWD），**必须严格遵守以下链接地址与握手契约**：

| 区域 | 起始地址 | 结束地址 | 大小 | 说明 |
| :--- | :--- | :--- | :--- | :--- |
| **OpenBootloader** | `0x08000000` | `0x08007FFF` | 32 KB | 出厂 CAN Bootloader，**禁止擦除**；固定 Classic CAN 500 kbit/s |
| **App 固件区** | `0x08008000` | `0x0807BFFF` | 464 KB | 新固件链接起点；必须在启动代码里设 **`SCB->VTOR = 0x08008000`** |
| **配置页 A** | `0x0807C000` | `0x0807DFFF` | 8 KB | 原厂 TLV+CRC32 Ping-Pong 配置页（自研固件可复用为参数区） |
| **配置页 B** | `0x0807E000` | `0x0807FFFF` | 8 KB | 原厂 TLV+CRC32 Ping-Pong 配置页 |
| **App SRAM** | `0x20000000` | `0x20023FEF` | 144 KB - 16 B | 常规 `.data`/`.bss`/Heap/Stack，`_estack = 0x20023FF0` |
| **NO_INIT 握手区** | `0x20023FF0` | `0x20023FFF` | 16 B | 软复位不清零；写入 `*(uint32_t*)0x20023FF0 = 0xB00710AD` 后执行 `NVIC_SystemReset()` 即可停留在 OpenBootloader 等待刷机 |

> **Bootloader 启动行为**：上电后 OpenBootloader 在 `PB6/PB7`（500 kbit/s Classic CAN）等待 **200 ms** 的 `SYNC` 帧（ID `0x128`，数据 `0x7F`），超时即跳转至 `0x08008000`。若直接通过 SWD 裸刷全片，则 App 可自行决定是否从 `0x08000000` 起跑。

---

## 3. MCU 全引脚分配与复用映射表

### 3.1 实际有效工作引脚总表

| 引脚 | 信号名称（源码宏） | 外设 / 功能 | AF 编号 | GPIO 模式与电气属性 | 关键硬件说明 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **PA1** | `IU_OP1P` | `PGA1_VP` → `ADC1_CH1+` | Analog | 模拟输入 | ⚠ **实际对应桥臂 3（W 相 / `i_c`）** 低边分流正端（见 5.2 节） |
| **PA2** | `IU_OP1N` | `PGA1_VM` → `ADC1_CH1-` | Analog | 模拟输入 | ⚠ **实际对应桥臂 3（W 相 / `i_c`）** 低边分流负端 |
| **PA3** | `IV_OP2N` | `PGA2_VM` → `ADC2_CH1-` | Analog | 模拟输入 | 对应桥臂 2（V 相 / `i_b`）低边分流负端 |
| **PA4** | `IV_OP2P` | `PGA2_VP` → `ADC2_CH1+` | Analog | 模拟输入 | 对应桥臂 2（V 相 / `i_b`）低边分流正端 |
| **PA5** | `IW_OP3N` | `PGA3_VM` → `ADC3_CH1-` | Analog | 模拟输入 | ⚠ **实际对应桥臂 1（U 相 / `i_a`）** 低边分流负端（见 5.2 节） |
| **PA6** | `IW_OP3P` | `PGA3_VP` → `ADC3_CH1+` | Analog | 模拟输入 | ⚠ **实际对应桥臂 1（U 相 / `i_a`）** 低边分流正端 |
| **PA7** | `MOS_TEMP` | `ADC2_CH2` (规则组) | Analog | 模拟输入 | 驱动板 MOS NTC 温度（高边 NTC，温度升高电压升高） |
| **PA8** | `GHS_U` | `ATIM1_CH1` | `GPIO_AF3` | 复用推挽, 无上下拉, 12mA, Fast | 桥臂 1 (U 相) 上管 PWM，高有效 |
| **PA9** | `GHS_V` | `ATIM1_CH2` | `GPIO_AF3` | 复用推挽, 无上下拉, 12mA, Fast | 桥臂 2 (V 相) 上管 PWM，高有效 |
| **PA10** | `GHS_W` | `ATIM1_CH3` | `GPIO_AF3` | 复用推挽, 无上下拉, 12mA, Fast | 桥臂 3 (W 相) 上管 PWM，高有效 |
| **PA11** | `USB_DM` | `USBFS_DM` | `GPIO_AF10` | 复用推挽 | USB 2.0 FS D-（出货板仅焊点） |
| **PA12** | `USB_DP` | `USBFS_DP` | `GPIO_AF10` | 复用推挽 | USB 2.0 FS D+（出货板仅焊点） |
| **PA13** | `SWDIO` | SWD 调试数据 | SWD | 保持 SWD | 烧录口（禁用 JTAG 时须保留 SWD） |
| **PA14** | `SWDCLK` | SWD 调试时钟 | SWD | 保持 SWD | 烧录口 |
| **PA15** | `ENC_SPI_NSS` | 主编码器 CS | GPIO | 推挽输出, 12mA, Fast, 默认高 | 转子侧 KTH7823 片选（低有效），**需先禁 JTAG** |
| **PB3** | `SPI_SCK` | `SPI1_SCK` | `GPIO_AF2` | 复用推挽, 无上下拉, 12mA, Fast | 双编码器 SPI 时钟（7.5 MHz, Mode 3），**需先禁 JTAG** |
| **PB4** | `SPI_MISO` | `SPI1_MISO` | `GPIO_AF2` | 复用推挽, 无上下拉, 12mA, Fast | 双编码器 SPI 数据回读，**需先禁 JTAG** |
| **PB5** | `SPI_MOSI` | `SPI1_MOSI` | `GPIO_AF2` | 复用推挽, 无上下拉, 12mA, Fast | 双编码器 SPI 命令发送 |
| **PB6** | `CAN_TX` | `FDCAN2_TX` | `GPIO_AF27` | 复用推挽, 上拉, 12mA, Fast | CAN / CAN FD 发送（OpenBootloader 共用） |
| **PB7** | `CAN_RX` | `FDCAN2_RX` | `GPIO_AF28` | 输入 + 上拉, 12mA, Fast | CAN / CAN FD 接收（OpenBootloader 共用） |
| **PB10** | `USART_TX` | `USART3_TX` | `GPIO_AF17` | 复用推挽, 12mA, Fast | 调试串口 TX（115200 8N1） |
| **PB11** | `USART_RX` | `USART3_RX` | `GPIO_AF18` | 输入 | 调试串口 RX（115200 8N1） |
| **PB13** | `GLS_U` | `ATIM1_CH1N` | `GPIO_AF5` | 复用推挽, 无上下拉, 12mA, Fast | 桥臂 1 (U 相) 下管 PWM，高有效 |
| **PB14** | `GLS_V` | `ATIM1_CH2N` | `GPIO_AF5` | 复用推挽, 无上下拉, 12mA, Fast | 桥臂 2 (V 相) 下管 PWM，高有效 |
| **PB15** | `GLS_W` | `ATIM1_CH3N` | `GPIO_AF5` | 复用推挽, 无上下拉, 12mA, Fast | 桥臂 3 (W 相) 下管 PWM，高有效 |
| **PD1** | `SEC_ENC_SPI_NSS` | 副编码器 CS | GPIO | 推挽输出, Fast, 默认高 | 齿轮侧 KTH7823 片选（低有效） |
| **PE7** | `VBUS_AD` | `ADC3_CH4` (规则组) | Analog | 模拟输入 | 直流母线电压分压采样 |
| **PE8** | `MOT_TEMP` | `ADC3_CH6` (规则组) | Analog | 模拟输入 | 电机内部 NTC 温度采样（低边 NTC，温度升高电压降低） |

### 3.2 源码中遗留 / 冲突 / 存疑引脚说明（切勿被宏名误导）

`hw_config.h` 和 `gpio.c` 保留了不少来自早期开发板或 ODrive 移植阶段的残留宏定义，**重写固件时切勿照搬**：

| 引脚 | 残留宏名 | 实际情况与风险 |
| :--- | :--- | :--- |
| **PB14** | `RM_EN_Pin` | ⚠ **极高危冲突**！原厂 `MX_GPIO_Init()` 先把它拉高，随后 `MX_TIM1_Init()` 立刻覆写为 **`ATIM1_CH2N` (`GLS_V`)**。若在新固件中把它当普通 GPIO 拉高会导致 V 相下管常通！ |
| **PB15** | `MUX1_Pin` | ⚠ **极高危冲突**！原厂 `MX_GPIO_Init()` 先把它拉低，随后 `MX_TIM1_Init()` 立刻覆写为 **`ATIM1_CH3N` (`GLS_W`)**（OpenBootloader 中误拉高它也是导致 ROM DFU 触发电源复位的原因之一）。 |
| **PE6** | `LED_Pin` | 存疑状态：`MX_GPIO_Init()` 中配置 `PE6` 时**未使能 `GPIOE` 时钟**（`GPIOE` 时钟在之后的 `MX_ADC3_Init()` 才开），因此 `PE6` 实际上一直保持复位默认态。如需使用板载状态灯，请先开 `GPIOE` 时钟再实测确认。 |
| **PC13** | `MUX2_Pin` | `MX_GPIO_Init()` 将其输出拉高，但在 `docs/DEV.md:2447` 中明确说明 CBL89 无可用接口复用开关。 |
| **PD2** | `USART_EN_Pin` | `usart.c` 初始化为推挽输出但全程未读写电平（原 RS485 方向脚，本板未实现 RS485）。 |
| **PC0 / PC1 / PC14 / PC15 / PA0** | `AUX_H/L`, `DIR_IN`, `GPIO1/2`, `PWM_IN_OUT` | 仅在 `hw_config.h` 定义，全工程未初始化也未使用。 |
| **PB11** | `IV_OP3OUT_COMP_Pin` | 残留宏，与 `USART3_RX` 重叠，全工程未使用。 |
| **PB6 / PB7** | `EXT_SCL_TX`, `EXT_SDA_RX` | 残留宏，实际为 `FDCAN2_TX / RX`。 |

---

## 4. 三相功率级、PWM 时序与极性倒推

### 4.1 ATIM1 高级定时器核心寄存器参数

| 参数 | 配置值 | 物理效果 |
| :--- | :--- | :--- |
| 时钟源 | `SYSCLK = 240 MHz` | 1 tick = `4.1667 ns` |
| 预分频 `Prescaler` | `0` | 计数时钟 240 MHz |
| 计数模式 | `TIM_CNT_MODE_CENTER_ALIGN1`（中央对齐模式 1） | 向上计数 0→3000，向下计数 3000→0 |
| 自动重装值 `AR (ARR)` | **`3000`** | PWM 载波周期 = `2 × 3000 = 6000 tick = 25 µs`（**40 kHz**） |
| 重复计数器 `REPCNT` | **`1`**（经特定 priming 序列启动） | 每 2 次溢出（即每完整 PWM 周期一次）产生 `UEV` 与 `TRGO` |
| 输出比较模式 | `TIM_OCMODE_PWM1`（CH1/2/3）+ 预装载使能 | `CNT < CCR` 时 `CHx=HIGH, CHxN=LOW`；`CNT > CCR` 时 `CHx=LOW, CHxN=HIGH` |
| 输出极性 | `OCPolarity = HIGH`, `OCNPolarity = HIGH` | **上管与下管均为高电平导通** |
| 空闲状态 | `OCIdleState = RESET`, `OCNIdleState = RESET` | 关断时所有 6 路门极输出低电平（全部关断） |
| 硬件死区 `DeadTime` | **`20`（20 ticks @ 240 MHz）** | **83.33 ns**（占空比当量 `20 / 6000 = 0.003333`） |
| 主输出使能控制 | `TIM_AUTO_OUTPUT_DISABLE` (`AOEN=0`) | 使能：`ATIM1->BKDT |= TIM_BKDT_MOEN`<br>关断：`ATIM1->BKDT &= ~(TIM_BKDT_AOEN \| TIM_BKDT_MOEN)` |
| 触发输出 `TRGO` | `TIM_TRGO_SRC_UPDATE` | 在 `CNT = 3000`（峰值）处同步触发 ADC1/2/3 注入转换及 `ATIM1_UP_IRQn` |

### 4.2 关键启动时序：如何保证 UEV/TRGO 落在 PWM 峰值（下管导通窗口）

在 `PWM1` + `OCPolarity=HIGH` + `OCNPolarity=HIGH` 下：
- 当 `CNT = 0`（谷值）时：`CNT < CCR`，**三相上管全通、三相下管全关** → 低边分流电阻**无相电流**！
- 当 `CNT = ARR = 3000`（峰值）时：`CNT > CCR`，**三相上管全关、三相下管全通** → 低边分流电阻**同时流过三相电流**，且处于下管导通窗口正中央（避开开关振铃）！

因此 `tim.c:128-132` 采用了必须严格复现的初始化顺序：
```c
TIM_EnableCtrlPwmOutputs(ATIM1, DISABLE);
ATIM1->REPCNT = 0;                          // 先装 0
TIM_GenerateEvent(ATIM1, TIM_EVT_SRC_UPDATE); // 软件 UG，把 0 装入内部递减计数器
ATIM1->REPCNT = 1;                          // 再把重装影子值改为 1（不要再发 UG！）
TIM_ClrIntPendingBit(ATIM1, TIM_INT_UPDATE);
TIM_Enable(ATIM1, ENABLE);                  // 启动计数：首次到达 CNT=3000 触发 UEV 并重载 REPCNT=1，此后永远在峰值触发！
```

### 4.3 `INVERT_DTC = 1` 与物理电流极性的完整闭环推导

这是从零编写新 FOC 固件时**最容易搞反**的地方。通过交叉核对 `tim.c`、`foc.c`、`phase_current_law.h` 和 `dtc_comp.h`，可以 100% 锁定 CBA03 硬件的真实电气极性：

1. **功率管驱动极性**：高电平有效（`CHx = HIGH` 导通上管，`CHxN = HIGH` 导通下管）。
2. **占空比与端电压关系**（在 `PWM1` 模式下）：
   - 上管高电平占比（相端平均电压比 $V_{\text{phase}}/V_{\text{bus}}$）$= \frac{\text{CCR}}{\text{ARR}}$
   - 下管高电平占比（低边导通窗口占比）$= \frac{\text{ARR} - \text{CCR}}{\text{ARR}}$
3. **分流电阻与片内 PGA 接线极性**：
   - 在原厂 `robot_mc` 中，`INVERT_DTC = 1`，即 $\text{CCR} = \text{ARR} \cdot (1 - \text{dtc})$。
   - 当原厂软件增大 `dtc_u` 时，`CCR` 减小 → **U 相端电压降低** → 电流**从电机绕组流入 U 相桥臂**，经 U 相下管与 5 mΩ 分流电阻流入地（GND）。
   - 此时分流电阻上端（MOSFET Source 侧）电压高于 GND 侧，导致片内 PGA 输出 $V_{\text{VP}} - V_{\text{VM}} > 0$，ADC 计数值增大（`raw > 2048`），软件算出 `i_a = +I_SCALE * (raw - offset) > 0`！
   - 也就是说：**原厂硬件 PGA 正端 (`VP`) 接在低边 MOSFET 源极（分流电阻上端），负端 (`VM`) 接在功率地（GND 侧）！** 因此 `raw > offset` 物理上表示**电流从电机灌入桥臂（下管导通流向地）**，而 `raw < offset` 表示**电流从桥臂流出进入电机**。

#### 两种自研 FOC 极性实现方案对照表（任选其一，内部必须自洽！）

| 设计项 | 方案 A：沿用原厂约定（`INVERT_DTC = 1`） | 方案 B：标准教科书正向约定（推荐，直觉更清晰） |
| :--- | :--- | :--- |
| **相电流正方向定义** | 流出电机、灌入桥臂（下管→地）为正 | 流出桥臂、灌入电机绕组为正 |
| **相电流换算公式** | `i = +I_SCALE * (raw - offset)` | **`i = -I_SCALE * (raw - offset)`**（取负号！） |
| **PWM 占空比写 CCR** | `CCR = ARR * (1.0f - dtc)` | **`CCR = ARR * dtc_high`**（`dtc_high` 越大电压越高） |
| **线性调制范围限制** | `dtc ∈ [0.0, 0.9]`（或 `[0.05, 0.95]` 留低边窗） | **`dtc_high ∈ [0.1, 1.0]`**（或对称 `[0.05, 0.95]`，注意最大占空比不可到 1.0，须为低边采样留出窗口！） |
| **低边采样窗口计算** | `low_ticks = ARR - CCR = ARR * dtc` | `low_ticks = ARR - CCR = ARR * (1.0f - dtc_high)` |
| **KCL 需重建的坏相** | `dtc` **最小**（`CCR` 最大）的那一相 | `dtc_high` **最大**（`CCR` 最大）的那一相 |
| **死区补偿方向** | `dtc += dt_comp * sign'(i)` | `dtc_high += dt_comp * sign'(i)`（因为此时 `i>0` 时死区续流走下管体二极管拉低电压，需增大 `dtc_high` 补回） |

### 4.4 死区与逆变器非线性实测特性

根据 `docs/DEV.md` 在 36.8 V 母线上的 d 轴静态 V/I 实测：
- **硬件死区**：`20 tick / 6000 tick = 0.003333`（83.3 ns），约贡献 `0.123 V` 电压损失（占总压降 41%）。
- **MOSFET + 体二极管正向压降折合**：约 `0.21 V`（占总压降 59%）。
- **合计总等效死区占空比当量**：**`0.008`**（在 36.8 V 下可消除 92%~98% 的零点截距误差，将截距从 `+0.335 V` 压至 `~0.006 V`）。
- **死区补偿上限**：不可超过 `0.012`（`≥ 0.016` 会引入等效负阻导致零电流附近自激振荡）。
- **过零平滑宽度 `tol`**：需大于开关纹波幅值，48 V / 45 µH / 40 kHz 下实测纹波约 2~3 A pk-pk，推荐 **`tol = 0.5 A`**。

---

## 5. 模拟采样链路（相电流、母线电压、温度）

### 5.1 ADC 与 DMA 资源分配总表

| ADC 实例 | 通道组 | 通道号 | 对应引脚 / 内部源 | 采样时间 | 触发源 | DMA 通道 / 读取方式 | 物理信号 |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **ADC1** | 注入组 Rank 1 | `ADC_CH_1` (差分) | 内部直连 `PGA1_P / PGA1_N` (`PA1+`, `PA2-`) | `7.5 cycles` (0.25 µs) | `ATIM1_TRGO` | 轮询 `JENDC` 读 `ADC1->JDAT1` | **桥臂 3（W 相 / `i_c`）相电流** |
| **ADC2** | 注入组 Rank 1 | `ADC_CH_1` (差分) | 内部直连 `PGA2_P / PGA2_N` (`PA4+`, `PA3-`) | `7.5 cycles` (0.25 µs) | `ATIM1_TRGO` | 轮询 `JENDC` 读 `ADC2->JDAT1` | **桥臂 2（V 相 / `i_b`）相电流** |
| **ADC2** | 规则组 Rank 1 | `ADC_CH_2` (单端) | `PA7` | `71.5 cycles` (2.38 µs) | `ATIM1_TRGO` (下降沿) | `DMA1_CH1` 循环搬运 → `[0]` | **驱动板 MOS NTC 温度** |
| **ADC3** | 注入组 Rank 1 | `ADC_CH_1` (差分) | 内部直连 `PGA3_P / PGA3_N` (`PA6+`, `PA5-`) | `7.5 cycles` (0.25 µs) | `ATIM1_TRGO` | 轮询 `JENDC` 读 `ADC3->JDAT1` | **桥臂 1（U 相 / `i_a`）相电流** |
| **ADC3** | 规则组 Rank 1 | `ADC_CH_4` (单端) | `PE7` | `71.5 cycles` (2.38 µs) | `ATIM1_TRGO` (下降沿) | `DMA1_CH2` 循环搬运 → `[1]` | **直流母线电压 `VBUS`** |
| **ADC3** | 规则组 Rank 2 | `ADC_CH_6` (单端) | `PE8` | `71.5 cycles` (2.38 µs) | `ATIM1_TRGO` (下降沿) | `DMA1_CH2` 循环搬运 → `[2]` | **电机内部 NTC 温度** |

> **初始化顺序注意**：`main.c:495-536` 在执行 `ADC_CalibrationOperation()` 前必须把所有规则组与注入组切为软件触发，等待 `ADCx->CTRL2 & ADC_CTRL2_ENCAL` 硬件清零后再恢复 `ATIM1_TRGO` 触发；此外原厂代码对 `ADC3` 仅执行了差分校准（遗漏单端校准），自研固件建议对 `ADC2` 和 `ADC3` 均执行 `SINGLE_MODE` + `DIFF_MODE` 两次校准。

### 5.2 相电流采样电路与重大物理相序警示

#### ⚠ 重大硬件陷阱：源码引脚宏名与物理桥臂映射相反！

虽然 `hw_config.h` 把 `PA1/PA2` 命名为 `IU_OP1P/N`、把 `PA6/PA5` 命名为 `IW_OP3P/N`，但在经台架充分验证的 `foc.c:86-88` 及低边采样重建逻辑 `foc.c:115-128` 中，**物理桥臂与 ADC/PGA 的真实一一对应关系为**：

| 物理桥臂 | PWM 通道（上管 / 下管） | 实际对应的分流采样引脚 | 片内 PGA 通道 | 实际 ADC 寄存器 |
| :--- | :--- | :--- | :--- | :--- |
| **桥臂 1 (Phase A / U)** | `ATIM1_CH1` / `CH1N` (`PA8` / `PB13`) | **`PA6` (`VP`) / `PA5` (`VM`)** | **PGA3** | **`ADC3->JDAT1`** |
| **桥臂 2 (Phase B / V)** | `ATIM1_CH2` / `CH2N` (`PA9` / `PB14`) | **`PA4` (`VP`) / `PA3` (`VM`)** | **PGA2** | **`ADC2->JDAT1`** |
| **桥臂 3 (Phase C / W)** | `ATIM1_CH3` / `CH3N` (`PA10` / `PB15`) | **`PA1` (`VP`) / `PA2` (`VM`)** | **PGA1** | **`ADC1->JDAT1`** |

> 如果新固件误将 `ADC1` 当作 U 相（`ATIM1_CH1`）、将 `ADC3` 当作 W 相（`ATIM1_CH3`），将导致 Clarke/Park 变换坐标系严重错相、低边 KCL 重建选错相，电流环上电即失稳！

#### 片内 PGA 配置与电流换算公式

- **分流电阻**：$R_{\text{shunt}} = 5\text{ m}\Omega = 0.005\ \Omega$
- **ADC 参考电压**：$V_{\text{REF}} = 3.3\text{ V}$，12-bit 满刻度 $2^{12} = 4096$
- **片内 PGA 配置**（`pga.c`）：
  - `DiffModeEn = ENABLE`，双通道均使能（`PGA_Channel1` & `PGA_Channel2`）
  - 增益配置：`PGA_CTRL_CH1GAIN_24_DIFF_48`（字段码 `6`），在 N32H473 上其**实际差分增益为 $G_{\text{diff}} = 24 / 2 = 12$**（注：旧版用 `32_DIFF_64` 实际增益 16）
  - ADC1/2/3 通过 `ADC_EnableCH1PositiveEndConnetPGA_P` 与 `ADC_EnableCH1NegtiveEndConnetPGA_N` 内部直连对应 PGA 差分输出，无需外部运放引脚走线
- **转换公式**：
  $$I_{\text{scale}} = \frac{V_{\text{REF}} / 4096}{R_{\text{shunt}} \times G_{\text{diff}}} = \frac{3.3 / 4096}{0.005 \times 12} = 0.013427734375\text{ A/count}$$
- **静态零点**：约 `2048`（实际每次上电在门极关断状态平均 60,000 次样本扣除偏置 `adc_*_offset`）
- **模拟不饱和满量程**：$\pm 2048 \times 0.013427734375 = \mathbf{\pm 27.50\text{ A}}$
- **过流保护安全裕度**：若采用 `1.5 × I_MAX` 作为软件过流跳闸阈值，在 `I_MAX = 12 A` 时跳闸点为 `18 A`（约 1341 counts，占 2048 量程的 65%），保留了充足的未饱和检测裕度。

#### 低边分流最小导通窗口与 KCL 三相重建

- 低边导通窗口长度（距离采样点 $CNT = ARR$ 最近一次开关沿的时间）：
  $$\text{win\_ticks} = \text{ARR} - \text{CCR}$$
- 当某一相 $\text{win\_ticks} < 0.15 \times \text{ARR} = 450\text{ ticks}$（约 `1.875 µs`，扣除 83 ns 死区后约 `1.79 µs`）时，该相分流读数受开关振铃与建立时间污染不可信，必须按星形接法 KCL 从另外两相重建：
  $$i_x = -i_y - i_z$$
- **注意**：低边窗口判定必须在物理桥臂序号（`i_a ↔ CCDAT1`, `i_b ↔ CCDAT2`, `i_c ↔ CCDAT3`）下完成，即在任何软件 `PHASE_ORDER` 交换之前执行。

### 5.3 母线电压采样电路（VBUS）

- **引脚与通道**：`PE7` → `ADC3_CH4`（单端，12-bit）
- **电阻分压网络倒推**（源自 `hw_config.h:174`）：
  $$\text{Divider} = \frac{R_{\text{top}} + R_{\text{bot}}}{R_{\text{bot}}} = \frac{93.91}{3.01} = \frac{90.9\text{ k}\Omega + 3.01\text{ k}\Omega}{3.01\text{ k}\Omega} \approx 31.1993355$$
  （`90.9 kΩ` 与 `3.01 kΩ` 均为标准 E96 1% 精密电阻值）
- **电压换算公式**：
  $$V_{\text{bus}} = \text{ADC}_{\text{vbus}} \times V_{\text{scale}}, \quad V_{\text{scale}} = \frac{3.3 \times (93.91 / 3.01)}{4096} = 0.02513618342504\text{ V/count}$$
- **量程与电压等级**：
  - ADC 满量程电压：**`102.96 V`**
  - 硬件绝对耐压红线（手册警告）：**`< 72 V`**
  - 固件默认硬过压关断阈值（`FAULT_OV`）：**`67.0 V`**
  - 固件默认软限矩电压上限（`V_BUS_MAX`）：**`60.0 V`**
  - 台架常规运行母线电压：**`24 V ~ 48 V`**

### 5.4 双路 NTC 温度采样电路（MOS 与电机）

| 通道 | 引脚 / ADC | 分压拓扑（由多项式单调性反推） | 原厂 3 阶 Horner 多项式 ($x = \text{raw}/4096$) | 默认保护门限 |
| :--- | :--- | :--- | :--- | :--- |
| **MOS 温度** | `PA7` / `ADC2_CH2` | **高边 NTC**（`3.3V — NTC — PA7 — R_pull — GND`），升温→ADC 增大 | $T_{\text{mos}}(x) = 296.7 x^3 - 385.7 x^2 + 257.1 x - 26.81$ | 75 °C 降流，95 °C 归零，100 °C 锁故障 |
| **电机温度** | `PE8` / `ADC3_CH6` | **低边 NTC**（`3.3V — R_pull — PE8 — NTC — GND`），升温→ADC 减小 | $T_{\text{mot}}(x) = -296.7 x^3 + 504.3 x^2 - 375.8 x + 141.3$ | 75 °C 降流，95 °C 归零，100 °C 锁故障 |

- **电路参数反推**：两组多项式满足严格镜像对称 $T_{\text{mot}}(x) \approx T_{\text{mos}}(1 - x)$；在 25 °C 处 $x \approx 0.314$、75 °C 处 $x \approx 0.755$，对应典型 **10 kΩ NTC（$B_{25/85} \approx 3950\text{ K}$）配合 ~4.6–4.7 kΩ 分压电阻**（移植自 ODrive v3）。
- ⚠ **实板标定提醒**：原厂源码注释（`foc.c:340`, `docs/DEV.md:358`）明确指出该系数照搬自 ODrive，**尚未确认 CBL89 实板分压阻值是否与 ODrive 完全一致**；自研固件在启用过温关断保护前，务必在室温及已知温度下读取 `PA7` / `PE8` 原始 ADC 值做实测核对。

---

## 6. 双磁编码器子系统（KTH7823 + 韦尼尔双齿轮）

### 6.1 编码器芯片与 SPI 通信规范

- **器件型号**：两颗 **Conntek KTH7823** 16-bit 霍尔绝对磁编码器
- **分辨率**：`CPR = 65536`（16-bit 无符号整数，`0 ~ 65535` 线性对应 `0° ~ 360°`）
- **噪声特征**：台架静止实测原始计数标准差 **`σ ≈ 4.3 counts`**（约 `0.0236°` 机械角）
- **SPI1 配置参数**：
  - **外设时钟**：APB2 = 120 MHz，`BaudRatePres = SPI_BR_PRESCALER_16` → **SCK = 7.5 MHz**（KTH7823 上限 10 MHz）
  - **工作模式**：**SPI Mode 3（`CPOL = 1` 空闲高电平，`CPHA = 1` 第二边沿/上升沿采样）**
    > ⚠ 严禁误设为 Mode 0！KTH7823 在 SCK 下降沿更新 MISO，用 Mode 0 会在数据跳变沿抢跑采样，造成 16-bit 读数随机整体左/右移 1 bit（表现为剧烈高位跳变）。
  - **数据格式**：16-bit 全双工，MSB First，软件管理片选（低电平有效）
  - **读角度命令**：发送 `0x0000`（1 个 16-bit 半字），同时接收 16-bit 角度值
  - **传输耗时**：`16 bits / 7.5 MHz = 2.13 µs`（约 521 CPU 周期），可在 40 kHz ISR 入口立即启动 DMA，与 ADC 等待及故障检测并行重叠执行，实现近零等待！
- **DMA2 配置**（**极关键的 N32H473 硬件细节**）：
  - `DMA2_CH2` → `DMA_REMAP_SPI1_TX`（Memory → `SPI1->DAT`，16-bit 半字，`BufSize = 1`）
  - `DMA2_CH1` → `DMA_REMAP_SPI1_RX`（`SPI1->DAT` → Memory，16-bit 半字，`BufSize = 1`）
  - **务必先调 `DMA_StructInit()` 并将 `BURST_BYPASS = DMA_BURST_BYPASS_DISABLE`, `BURST_LEN = DMA_BURST_LEN_SINGLE`**，防止 `DMA2->BURSTEN`（`0x400204A8`）残留位开启 burst 导致单半字 SPI 传输永久卡死！
- **JTAG 重映射**：`PA15` (`ENC_NSS`)、`PB3` (`SCK`)、`PB4` (`MISO`) 复位默认归 JTAG 占用，初始化 SPI1 前**必须执行**：
  ```c
  GPIO_ConfigPinRemap(GPIOA_PORT_SOURCE, GPIO_PIN_SOURCE0, GPIO_RMP_SWJ_SWD);
  ```

### 6.2 韦尼尔双齿轮断电绝对多圈记忆参数

两颗 KTH7823 共用 `SPI1`（`PB3/PB4/PB5`），片选独立：
- **主编码器（转子侧）**：片选 `PA15`，40 kHz 实时采样，负责换相电角度、多圈计数与测速。
- **副编码器（副齿轮侧）**：片选 `PD1`，**不进 40 kHz 实时中断**，仅在上电启动（或标定/诊断、门极关闭且屏蔽 `ATIM1_UP_IRQn` 时）读取；读到 `0x0000` 或 `0xFFFF` 视为未贴片/无应答。

**CBA03（MZW55）台架实测机械传动参数**（`docs/DEV.md:239-245`, `params.json`）：

| 参数 | 实测值 | 说明 |
| :--- | :--- | :--- |
| 转子侧齿轮齿数 $T_1$ | **30** | 与副齿轮构成 30:27 (= 10:9) 韦尼尔差齿传动 |
| 副编码器齿轮齿数 $T_2$ | **27** | $k = T_1 - T_2 = 3$ |
| 副编码器方向 `reversed` | **`true`（反向）** | 实测传动比 $ds/d\theta = -1.1111$，解算前须镜像：`s_cnt = 65536 - sec_raw` |
| 韦尼尔相位定义 | $\Delta = \text{frac}(s - f)$ | $f = \text{raw}_1 / 65536,\; s = (65536 - \text{raw}_2) / 65536$ |
| 无歧义多圈记忆窗口 | **$\pm 4.5$ 转子圈** | $\pm \frac{T_2}{2|T_1 - T_2|} = \pm \frac{27}{6} = \pm 4.5$ 转子圈 |
| 折合输出轴记忆范围 | **$\pm 0.5$ 输出圈（$\pm \pi\text{ rad}$）** | 减速比 `GR = 9.0`，断电期间输出轴转动不超过 ±180° 均可精确无歧义恢复绝对位置 |

---

## 7. 通信与调试接口（CAN FD / USB / USART / SWD）

### 7.1 FDCAN2（CAN 2.0 & CAN FD）硬件配置

- **外设与引脚**：`FDCAN2`（非 FDCAN1！），`PB6` (`AF27` `TX`)、`PB7` (`AF28` `RX`, 上拉输入)
- **内核时钟**：`40 MHz`（`PLL 240 MHz / 6`）
- **板载物理层**：内置固定 **120 Ω 终端电阻**（无 GPIO 开关）；收发器环回延迟约 `100~250 ns`
- **已验证位时序表（基于 40 MHz 内核时钟）**：

| 域 / 速率 | Prescaler | TimeSeg1 | TimeSeg2 | SJW | 总 TQ | 采样点 | 备注 |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :--- |
| **仲裁域 1 Mbit/s** (CyberBeast) | 1 | 31 | 8 | 2 | 40 | **80.0%** | CiA / ODrive 推荐 |
| **仲裁域 1 Mbit/s** (Legacy) | 1 | 34 | 5 | 2 | 40 | 87.5% | 兼容旧协议 |
| **仲裁域 500 kbit/s** (Bootloader) | 2 | 31 | 8 | 2 | 40 | 80.0% | OpenBootloader 固定速率 |
| **FD 数据域 2 Mbit/s** | 1 | 15 | 4 | 1 | 20 | **80.0%** | 无需强制 TDC |
| **FD 数据域 4 Mbit/s** | 1 | 7 | 2 | 1 | 10 | **80.0%** | 建议开启 TDC (`offset=7`) |
| **FD 数据域 5 Mbit/s** | 1 | 5 | 2 | 1 | 8 | **75.0%** | **必须开启 TDC** (`TDCO=TDCF=5`) |

> ⚠ **CAN FD 5 Mbit/s 必开 TDC**：5 Mbit/s 下 1 tq 仅 `25 ns`，收发器环回延迟（100~250 ns）会完全吞噬剩余采样裕量；不开启发送延迟补偿（`FDCAN_ConfigTxDelayCompensation` + `FDCAN_EnableTxDelayCompensation`）会导致节点把自身发送帧判错并迅速进入 **Bus-Off**！同时务必开启 `AutoRetransmission = ENABLE`（`CCCR.DAR = 0`）并实现 Bus-Off 自动恢复机制。

### 7.2 USB 2.0 FS 与 USART3

- **USB 2.0 FS**（`PA11/PA12`, `AF10`, 48 MHz）：出货板无实体座，开发/台架可飞线焊点使用；原厂采用 CDC + Vendor 复合设备（`VID = 0x16D0, PID = 0x117E`）。
- **USART3**（`PB10 TX AF17`, `PB11 RX AF18`）：`115200 bps, 8N1`，中断优先级建议低于 FOC 与 CAN；注意必须在中断中优先处理并清除 `USART_FLAG_OREF`（溢出标志），避免 Flash 擦写阻塞期间串口接收永久锁死。

### 7.3 SWD 烧录与调试注意事项

- **物理线序**：`3.3V / SWDCLK / GND / SWDIO`
- ⚠ **烧录时钟限速**：实测在 **5 MHz / 1 MHz SWD 时钟下存在静默写错与校验失败风险**（`AGENTS.md:94-103`），请将 J-Link / DAP-Link / PyOCD 的 SWD 时钟降至 **`250 kHz`** 并开启全镜像回读校验！

---

## 8. CBA03 电机本体与机械传动实测参数

以下数据综合自官方手册、`params.json` 默认配置及 `docs/DEV.md` 在 CBL89/MZW55 台架上的实测记录，可供新 FOC 算法建模、电流环/速度环初始增益设计与限幅保护参考：

| 参数类别 | 参数名称 | 数值 / 范围 | 来源与说明 |
| :--- | :--- | :--- | :--- |
| **电机本体** | 极对数 $p$ | **14** | 手册 3.3.2 & `params.json` 默认 14（注：换电机时由相序标定自动测得） |
| **电机本体** | 单相相电阻 $R_s$ | **~0.414 Ω**（实测 0.396–0.414 Ω） | `docs/DEV.md:401,571` 台架标定与静态 V/I 拟合 |
| **电机本体** | d/q 轴电感 $L_d / L_q$ | 实测台架：**22.8 µH / 45.3 µH**<br>`params.json` 默认：95 µH / 124 µH | `docs/DEV.md:401`（CBL89 实测弱凸极 $L_d < L_q$，建议新固件自行上电标定） |
| **电机本体** | 永磁体磁链 $\lambda_{pm}$ | **~1.852 – 1.885 mWb** | `docs/DEV.md:758-759` |
| **电机本体** | 电机端转矩常数 $K_t$ | **~0.0306 – 0.0334 N·m/A** | $K_t = 1.5 \cdot p \cdot \lambda_{pm}$；手册 3.3.2 标称台架约 `0.0334 N·m/A` |
| **电机本体** | 齿槽转矩等效电流 | `0.05 ~ 0.5 A` RMS ($i_q$ 当量) | 手册 3.3.4 验收指标 |
| **机械传动** | 行星减速比 $GR$ | **9.0** | `params.json` & `docs/DEV.md:246` |
| **机械传动** | 输出端转矩常数 $K_t \cdot GR$ | **~0.275 – 0.301 N·m/A** | — |
| **机械传动** | 输出端等效惯量 $J$ | **~0.000996 kg·m²** | 手册 3.3.4 & `params.json` 空载实测值 |
| **机械传动** | 双编码器齿轮齿数 | 主 **30** 齿 / 副 **27** 齿（副轴反向） | `docs/DEV.md:239-241` |
| **电气限幅** | 供电电压范围 | 推荐 `24 ~ 48 V`；软限 `60 V`；硬过压 `67 V`；绝不可超 `72 V` | 手册 3.1 + `hw_config.h` |
| **电气限幅** | 相电流限幅 | ADC 饱和 `±27.5 A`；板级硬上限 `12 A`（过流跳闸 `18 A`）；出厂保守 `4 A` | `hw_config.h:231` + 手册 3.3.1 |
| **电气限幅** | 额定功率 / 输出转矩 | ~100 W 级；默认输出限矩 `3.0 N·m`，MIT 满量程 `5.0 N·m` | 手册 2 & `params.json` |
| **控制环参考** | 电流环带宽 $f_{bw}$ | 推荐 `1000 ~ 2000 Hz`（40 kHz PWM 下 `2000 Hz` 实测穿越 `1544 Hz`、PM `68°`） | `docs/DEV.md:411-419`；极限约 `3032 Hz` @ PM `48°` |
| **控制环参考** | 速度环 / 位置环频率 | 推荐 `8 kHz` / `4 kHz`（40 kHz 分频 5 / 2）；参考 $\omega_c = 450\text{ rad/s}$ | `params.json` & `docs/DEV.md` |

---

## 9. 全新 FOC 固件开发硬件避坑清单（必读）

在从零编写新 FOC 固件并进行首次上电调试（Bring-up）时，请逐项核对以下 **12 条实板踩坑经验**：

1. **相电流通道物理反转（最致命）**
   - 切勿相信 `hw_config.h` 的宏名字面含义：`PA6/PA5` (`PGA3` → `ADC3`) 是 **桥臂 1 (U 相, `PA8/PB13`)** 的电流，`PA1/PA2` (`PGA1` → `ADC1`) 是 **桥臂 3 (W 相, `PA10/PB15`)** 的电流！上电开环给 U 相加小直流测试电流即可第一时间验证三相映射与符号。
2. **PWM 采样点必须在峰值（`CNT = ARR`），否则采不到电流**
   - 使用中心对齐 `PWM1` + 高有效互补输出时，必须执行 `REPCNT=0 → UG → REPCNT=1` 启动序列，确保 `TRGO` 与 `UP` 中断永远落在 `CNT = 3000`（三相下管同时导通的中点）。
3. **占空比方向、电流极性与 KCL 重建三者必须配套一致**
   - 硬件低边分流 `VP = MOSFET 源极`, `VM = GND`，因此 `raw > 2048` 代表电流从电机灌入下管。若你用标准正向占空比（`CCR = ARR * dtc_high`），请**务必对相电流取负号**，并把 KCL 坏相判据设为重建 `dtc_high` 最大（低边窗口 `ARR - CCR < 450 ticks`）的那一相。
4. **切勿把 PB14 / PB15 当成旧板 `RM_EN` / `MUX1` 拉高**
   - `PB14` 和 `PB15` 分别是 **V 相和 W 相的下管门极驱动**！在初始化 `ATIM1` 之前务必保持低电平或浮空下拉安全状态，避免上电瞬间直通炸管。
5. **SPI1 初始化前必须禁用 JTAG（保留 SWD）**
   - 未执行 `GPIO_RMP_SWJ_SWD` 时，`PA15`/`PB3`/`PB4` 被 JTAG 锁定，主编码器完全无输出。
6. **KTH7823 必须配置为 SPI Mode 3（`CPOL=1, CPHA=1`）**
   - 用 Mode 0 会出现随机 1-bit 移位毛刺；同时 SCK 不可超过 10 MHz（120 MHz / 16 = 7.5 MHz 为最优）。
7. **N32H473 DMA 必须显式初始化并关闭 Burst 模式**
   - 未调用 `DMA_StructInit()` 会导致 `DMA2->BURSTEN` 寄存器吃进栈上残留随机值，使 1-halfword SPI DMA 传输永远无法触发完成标志（TC）。
8. **ADC 校准后务必恢复 ADC2/ADC3 规则组外部触发**
   - 若校准时切到软件触发后漏恢复 `ADC3` 的 `ATIM1_TRGO`，则 `VBUS` 读数恒为 `0 V`，SVPWM 输出将全部归零或除零崩溃。
9. **N32H473 内部 Flash 64-bit 编程期间必须关中断且等 `BUSY` 清零**
   - 64-bit 编程要求两次 32-bit 写入连续发出；期间若被 40 kHz 中断打断去 Flash 取指，会造成 CPU 永久死锁直至看门狗复位。且操作任何 Flash 寄存器前都必须先确认 `FLASH_STS.BUSY == 0`。
10. **无硬件防反接、无制动电阻、无硬件比较器过流**
    - 首次 Bring-up **强烈建议使用带限流功能的可调稳压电源**（如 24 V / 1~2 A 限流），严禁直接接大倍率航模锂电池试跑未验证代码；严禁在 48 V 下做无保护急刹车以免回馈泵升电压击穿电源芯片。
11. **保留 OpenBootloader 与 SWD 低速烧录**
    - 若保留 CAN OTA 能力，链接脚本需从 `0x08008000` 起、`SCB->VTOR = 0x08008000`、禁止擦除前 32 KB 和末尾 16 KB；使用 J-Link / SWD 烧录时请限速 **250 kHz** 并开启校验。
12. **NTC 温度标定与 CAN FD 5M TDC**
    - 启用过温保护前请实测室温下 `PA7` / `PE8` 的 ADC 值核对分压曲线；若使用 CAN FD 5 Mbit/s 数据域，务必开启 TDC（`TDCO = TDCF = DataTimeSeg1`）。

---

## 附录：关键源码索引（供核查）

- 引脚与硬件常量：[robot_mc/Core/Inc/hw_config.h](./robot_mc/Core/Inc/hw_config.h)
- 时钟、ADC 校准与启动流程：[robot_mc/Core/Src/main.c](./robot_mc/Core/Src/main.c)
- ATIM1 40 kHz 互补 PWM 与峰值触发：[robot_mc/Core/Src/tim.c](./robot_mc/Core/Src/tim.c)
- 片内差分 PGA1/2/3 初始化：[robot_mc/Core/Src/pga.c](./robot_mc/Core/Src/pga.c)
- ADC1/2/3 注入组 + 规则组 DMA：[robot_mc/Core/Src/adc.c](./robot_mc/Core/Src/adc.c)
- SPI1 + DMA2（KTH7823 Mode 3）：[robot_mc/Core/Src/spi.c](./robot_mc/Core/Src/spi.c) & [robot_mc/Core/Src/position_sensor.c](./robot_mc/Core/Src/position_sensor.c)
- 电流采样映射、KCL 重建、NTC 与死区补偿：[robot_mc/Core/Src/foc.c](./robot_mc/Core/Src/foc.c)、[robot_mc/Core/Inc/phase_current_law.h](./robot_mc/Core/Inc/phase_current_law.h)、[robot_mc/Core/Inc/dtc_comp.h](./robot_mc/Core/Inc/dtc_comp.h)
- FDCAN2 时序与 TDC 配置：[robot_mc/Core/Src/can.c](./robot_mc/Core/Src/can.c)
- 链接脚本与内存布局：[robot_mc/N32H473CE_FLASH.ld](./robot_mc/N32H473CE_FLASH.ld) & [robot_mc/Core/Src/preference_writer.c](./robot_mc/Core/Src/preference_writer.c)
- 开发者台架实测记录：[robot_mc/docs/DEV.md](./robot_mc/docs/DEV.md)
