# ESP32-S31 QSPI AMOLED 450×600 副机硬件方案

## 1. 总体结构

```text
ESP32-S31-WROOM-3 / WT0132S31-S1
├── QSPI 4-lane AMOLED（RM690B0，450×600，RGB888） ── 51-pin FPC 直连主板（IM[1:0]=10，不使用转接板）
│   ├── GPIO8  CSX      ├── GPIO9  SCLK
│   ├── GPIO10 D0/SIO0  ├── GPIO11 D1/SIO1
│   ├── GPIO12 D2/SIO2  ├── GPIO13 D3/SIO3
│   ├── GPIO14 RESX     └── GPIO15 TE（可选）
├── GPIO19 ─────────────────── AMOLED_EN → BV6820A ENA（100k 下拉，默认关断）
├── I2C0（HP）──────────────── GTW623 触摸专用：SCL=GPIO16 / SDA=GPIO17 / INT=GPIO18（紧邻 QSPI 屏幕；RST=TCA9555 P04）
├── I2C1（HP）──────────────── TCA9555 专用：SCL=GPIO47 / SDA=GPIO46 / INT=GPIO48（16 路全用满）
├── LP_I2C0（port 2）───────── MPU6050 + CS43131 共用：SCL=GPIO2 / SDA=GPIO3 / MPU INT=GPIO4（RTCIO；CS43131 RST/INT=TCA P13/P14）
├── GPIO38/39/40 ───────────── 旋钮编码器 A/B/S 直连（PCNT + 按键）
├── SDIO slot0 ─────────────── SD 卡（GPIO20–25）
├── I2S0 ───────────────────── 外部音频输入（GPIO49/50/51，GPIO matrix）
├── I2S1 ───────────────────── 有线音频输出：I2S1 从机 ↔ CS43131（GPIO54/55/56）；GPIO35 可选 MCLK（CS4344 测试）
├── UART1 ──────────────────── 外部设备通信（GPIO52/53）
├── FUSB USB1P1_DN/DP ─────── USB-C（USB Serial/JTAG：烧录/日志/控制台；GPIO33/34 焊盘）
├── HUSB 专用 USB ──────────── USB-C（UAC2+CDC+HID+OTA / ROM USB-OTG 烧录）
├── GPIO6 / GPIO7 ──────────── 电源键（内部上拉，LP 唤醒）/ PWR_HOLD
├── GPIO42 ─────────────────── 电池分压 ADC1_CH0（≤3.3 V）
├── GPIO57 ─────────────────── 空闲；可选 BV6820A SWIRE 测试点（0Ω/DNP）
└── GPIO0/1 ────────────────── 32.768 kHz RTC 晶振
```

完整的 64-pin 符号位置、矩阵类型（M/F/G/S/D）和模块卡片见 [pinout.html](pinout.html)；
屏幕/触摸/BV6820A/TCA9555 的原理图网络表与 BOM 见
[screen-subsystem-schematic.md](screen-subsystem-schematic.md)。本文与这两份文件保持一致。

> 面板为 **QSPI 4-lane（IM[1:0]=10）**，**不使用转接板**：主板直接放 51P FPC 座连接面板 51-pin FPC
> （pin20/21/23–26 等直接进 S31）。整体按单板设计，上下板/板间连接器暂不考虑，尽量不跨板。

## 2. 方案选择

| 项目              | 选择与理由                                                                                                                                                                                                                                               |
| ----------------- | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| 屏幕              | AM240M450600ZS（2.4" AMOLED，450×600，RGB888，RM690B0），QSPI 4-lane；不用 8080，S31 无 MIPI DSI                                                                                                                                                        |
| QSPI 总线         | `SPI2_HOST` + GPIO matrix（GPIO8–13），目标 80 MHz（S31 GPSPI2 上限），首板 20/40/60 MHz 递升验证；原并行 LCD IOMUX 引脚释放                                                                                                                          |
| 控制脚            | RESX=GPIO14（10k 下拉），TE=GPIO15（可选撕裂同步），AMOLED_EN=GPIO19；无 DCX（QSPI 模式）                                                                                                                                                                |
| 背光/亮度         | AMOLED 自发光，没有 TPS61165/背光升压/GPIO57 PWM；亮度用 RM690B0 `0x51` 命令                                                                                                                                                                           |
| 面板电源          | BV6820A（SIBO AMOLED PMIC，WLCSP-8B）从 +3V3_SYS 生成 ELVDD/ELVSS；SWIRE 面板 pin12 直连 BV6820A A4（1M 下拉+TP1，MCU 默认不驱动，GPIO57 DNP 备份）                                                                                                      |
| 触摸              | GTW623，**专用 I2C0（SCL=GPIO16 / SDA=GPIO17 / INT=GPIO18）**，RST=TCA9555 P04；信号在面板 51-pin FPC 的 44–47/49–50 脚；引脚紧邻 QSPI 屏幕（GPIO8–15/19），PCB 靠近 QSPI FPC 放置；默认 3.3V 直连 + 预留 1.8V LDO/电平转换 footprint，自行处理 |
| 低速 IO           | **TCA9555 16-bit**（TSSOP-24，**专用 I2C1** 地址 0x20，GPIO46/47 + INT=GPIO48）；P00–P07/P10–P17 全部用满，无多余扩展脚                                                                                                                    |
| IMU / DAC I2C     | MPU6050 + CS43131 **共用 LP_I2C0**（SCL=GPIO2 / SDA=GPIO3 / MPU INT=GPIO4；RTCIO 脚，`LP_I2C_NUM_0`，100k 起/最高 400k，FIFO 16B）；CS43131 默认 MCU I2C 配置（地址 0x30–0x33，RST/INT=TCA P13/P14）                                            |
| 拨轮编码器        | A/B/S 直连 MCU GPIO38/39/40（原 LCD 时序脚释放）；A/B 用 PCNT 正交计数，S 按键输入                                                                                                                                                                       |
| 指示灯            | 普通 LED 接 TCA9555 P10（灌电流，低点亮）；不使用 WS2812                                                                                                                                                                                                 |
| 有线音频输出      | I2S1 从机（BCLK=GPIO54, WS=GPIO55, DOUT=GPIO56）；CS43131 为主机/晶振源，RESET/INT 接 TCA9555 P13/P14；GPIO35 预留可选 I2S1 MCLK（开发板外接 CS4344 测试用，Rev B CS43131 可悬空）                                                                       |
| 充电管理          | BQ24075 CE/EN1/EN2 接 TCA9555 P15/P16/P17；CHG/PG 状态接 P01/P02                                                                                                                                                                                         |
| 烧录/日志         | 双 USB-C：FUSB USB Serial/JTAG（GPIO33/34 USB1P1_DN/DP 焊盘 → FUSB USB-C）和 HUSB ROM USB-OTG（专用 USB_DP/DM）；不再使用 UART0 + CH343P，GPIO58/59 释放                                                                                                |
| 外部 JTAG         | 不使用；pad JTAG 复用为 GPIO54–57（I2S1 54–56，GPIO57 空闲/SWIRE 预留）；须保持 GPIO37 不被拉低使 USB2JTAG 选 FUSB                                                                                                                                     |
| 电源键 / 负载保持 | GPIO6 内部上拉、LP 可唤醒；GPIO7=PWR_HOLD 直接控负载开关/PMIC，不放扩展器                                                                                                                                                                                |
| RTC               | 单颗 32.768 kHz 晶振接 GPIO0/1                                                                                                                                                                                                                           |
| 电池检测          | GPIO42 ADC1_CH0，分压限制 ≤3.3 V                                                                                                                                                                                                                        |

### 2.1 为什么 QSPI 放 GPIO8–13（GPIO matrix）而不是 SPI2 IOMUX

S31 的 SPI2 IOMUX 两组脚：20–25 被 SD slot0 使用；52–57 被 UART1/I2S1 使用。因此 QSPI 使用
原并行 RGB 屏幕释放的连续 GPIO8–13，通过 SPI2_HOST GPIO matrix 路由。首板需验证 80 MHz
信号完整性（短走线/等长/可选 22–33 Ω 串阻）；若不稳定，先降 60/40 MHz，再考虑改 IOMUX 52–57
（需迁移音频/UART，属于改方案）。

### 2.2 去掉 IO 扩展器多余引脚

原 24-bit TCA6424A 使用 ST7701S 3-line SPI 的 P20–P22 以及 P23–P25 充电控制；QSPI 直驱后
P20–P22 不再需要，TCA6424A 出现 5 个空余脚。本方案把编码器迁回 MCU GPIO38/39/40 直连，
剩余低速信号正好 16 路，改用 **TCA9555 16-bit**，全部用满（P00–P07/P10–P17），并删除
TCA6424A、TCA_RST 上拉、P20–P27 空脚及对应电阻。

### 2.3 三路 I2C 分配（CS43131 默认 MCU I2C，与 MPU6050 共用）+ 触摸贴近 QSPI 屏幕

S31 共 3 个硬件 I2C 控制器（HP I2C0、HP I2C1、LP_I2C0），按模块分组：

| 模块              | 总线/端口                           | 引脚（SCL/SDA/INT）                | 备注                                                                                                                                             |
| ----------------- | ----------------------------------- | ---------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------ |
| GTW623 触摸       | HP I2C0（port 0）                   | GPIO16 / GPIO17 / GPIO18           | 独占；紧邻 QSPI GPIO8–15/19；PCB 触摸上拉/ESD/电平转换靠近 QSPI FPC 座，I2C 走线沿 FPC 同侧短距离出线并远离 QSPI SCLK                           |
| TCA9555           | HP I2C1（port 1）                   | GPIO47 / GPIO46 / GPIO48           | 独占；不再与 MPU6050 共享                                                                                                                        |
| MPU6050 + CS43131 | LP_I2C0（port 2，`LP_I2C_NUM_0`） | GPIO2 / GPIO3 / GPIO4（4=MPU INT） | 共用；RTCIO GPIO0–7；XTAL/RTC_FAST 40MHz；FIFO 16B；外部 4.7k 上拉 3.3V；MPU 0x68/0x69 + CS43131 0x30–0x33 不冲突；CS43131 RST/INT=TCA P13/P14 |

原触摸使用的 GPIO2/3/4 改给 MPU6050 + CS43131 的 LP_I2C0，原编码器 GPIO16/17/18 改给触摸
I2C0/INT，编码器迁到 GPIO38/39/40；这样触摸 SCL/SDA/INT 与 QSPI 屏幕引脚在同一侧/相邻位置，
走线最短。全板按单板集成，尽量不跨板。

## 3. S31 引脚分配

当前 MCU GPIO 用量：**44 已分配 + 10 空闲 + 8 保留/NC = 62**（模块另有 EN、3V3/GND、
USB 专用脚和 ANT 等非 GPIO）。

| GPIO         | 功能                                | 类型/说明                                                                                     |
| ------------ | ----------------------------------- | --------------------------------------------------------------------------------------------- |
| 0 / 1        | RTC 32.768 kHz 晶振 N/P             | 固定 RTC 脚，单晶振方案                                                                       |
| 2 / 3        | MPU6050 + CS43131 LP_I2C0 SCL / SDA | 共用总线；RTCIO 脚（仅 GPIO0–7 可用于 LP_I2C）；4.7k 上拉 3.3V                               |
| 4            | MPU6050 INT                         | 可选中断输入（GPIO4；CS43131 INT=TCA P14）                                                    |
| 5            | 空闲                                | 安全备用 GPIO                                                                                 |
| 6            | 电源键                              | 内部上拉，LP 可唤醒；短按休眠/唤醒                                                            |
| 7            | PWR_HOLD                            | 控负载开关/PMIC；长按关机时释放                                                               |
| 8            | 屏幕 QSPI CSX                       | 面板 pin21；SPI2_HOST GPIO matrix；10k 上拉                                                   |
| 9            | 屏幕 QSPI SCLK                      | 面板 pin20；SPI2_HOST GPIO matrix；80 MHz 目标                                                |
| 10           | 屏幕 QSPI D0/SIO0                   | 面板 pin23；SPI2_HOST GPIO matrix                                                             |
| 11           | 屏幕 QSPI D1/SIO1                   | 面板 pin24；SPI2_HOST GPIO matrix                                                             |
| 12           | 屏幕 QSPI D2/SIO2                   | 面板 pin25；SPI2_HOST GPIO matrix                                                             |
| 13           | 屏幕 QSPI D3/SIO3                   | 面板 pin26；SPI2_HOST GPIO matrix                                                             |
| 14           | 屏幕 RESX                           | 面板 pin15；直接 GPIO；10k 下拉                                                               |
| 15           | 屏幕 TE                             | 面板 pin13；撕裂同步输入（可选）                                                              |
| 16 / 17 / 18 | GTW623 触摸 I2C0 / INT              | 专用 I2C0：SCL=16 / SDA=17 / INT=18；紧邻 QSPI 屏幕引脚，就近走线到 51-pin FPC                |
| 19           | AMOLED_EN                           | → BV6820A ENA；100k 下拉，默认关断                                                           |
| 20–25       | SD slot0 D0–D3 / CLK / CMD         | SDIO 固定 IOMUX                                                                               |
| 26–32       | 模块内部 Flash（不引出）            | 保留，不可作 GPIO                                                                             |
| 33 / 34      | FUSB D− / D+                       | USB1P1_DN/DP 专用焊盘 → FUSB USB-C（USB Serial/JTAG）；不作普通 GPIO                         |
| 35           | I2S1 MCLK（可选）                   | 开发板外接 CS4344/从机 DAC 测试用；Rev B CS43131 为主机时可悬空                               |
| 36           | 空闲（VDD_SPI strap）               | 复位保持高/勿拉低                                                                             |
| 37           | USB2JTAG 选通（JTAG_SEL strap）     | 10k 上拉，复位时不可高阻并保持高：选 FUSB（烧录/日志可用）并释放 GPIO54–57；保守不作安全余量 |
| 38 / 39 / 40 | 编码器 A / B / S                    | 直连 MCU；A/B=PCNT 正交输入，S=按键输入；非 strap（原 LCD 时序脚释放）                        |
| 41           | NC                                  | 未引出                                                                                        |
| 42           | 电池 ADC                            | ADC1_CH0，分压 ≤3.3 V                                                                        |
| 43 / 44 / 45 | 空闲                                | 原 LCD DE/HSYNC/VSYNC 释放；普通 GPIO                                                         |
| 46           | I2C1 SDA                            | TCA9555 专用 I2C1 SDA（仅此模块），4.7k 上拉；GPIO matrix                                     |
| 47           | I2C1 SCL                            | TCA9555 专用 I2C1 SCL（仅此模块），4.7k 上拉；GPIO matrix                                     |
| 48           | TCA9555 INT                         | 开漏中断输入；10k 上拉；紧邻 I2C1                                                             |
| 49 / 50 / 51 | I2S0 BCLK / WS / DIN                | 外部音频输入（最高 192k/24，UART1 可协商）；GPIO matrix                                       |
| 52 / 53      | UART1 TX / RX                       | 外部设备通信；GPIO matrix                                                                     |
| 54 / 55 / 56 | I2S1 BCLK / WS / DOUT               | I2S1 从机：BCLK/WS 来自 CS43131，DOUT → CS43131；原 pad JTAG                                 |
| 57           | 空闲 / 可选 SWIRE 测试点            | 原背光 PWM 释放；预留 BV6820A SWIRE 0Ω/DNP；原 pad JTAG MTMS                                 |
| 58 / 59      | 空闲（UART0 TX/RX）                 | 原 UART0 + CH343P 已删除；可留测试点/调试 UART0，不再作烧录口                                 |
| 60           | 空闲（boot strap）                  | 保持高/勿强拉                                                                                 |
| 61           | BOOT 键                             | 下载 strap；拉低复位进入 ROM 下载                                                             |
| HUSB         | 专用 USB_DP / USB_DM                | 模块专用脚 40/41（64-pin 符号 33/34），不占 GPIO                                              |
| EN           | 复位                                | 专用 CHIP_PU，低有效，内部上拉                                                                |

空闲（10 个）：GPIO5、36、37、43、44、45、57、58、59、60。
其中官方 strap 为 GPIO36/37/60/61（61 为 BOOT 已分配）；GPIO38/39/40 已用作编码器且不是 strap；
GPIO35 已分配为可选 I2S1 MCLK（开发板 CS4344 测试）。
GPIO33/34 已作为 FUSB USB1P1 专用焊盘；GPIO58/59 为删除 UART0+CH343P 后释放的 UART0 测试点/空闲；
GPIO37 必须 10k 上拉保持高才能选 FUSB 并释放 GPIO54–57；GPIO57 保留 SWIRE 0Ω/DNP。

> 开发板 WT9932S31-TINY 上 GPIO46–57 位于 U5（DVP 2x9 排针焊盘，未焊接）/DVP FPC 区域；
> 使用 I2C1/I2S0/UART1/I2S1 需焊接 U5 或从对应焊盘引线。

## 4. TCA9555 分配（16/16 全部用满，无多余脚）

型号：TCA9555PWR（TSSOP-24）；**专用 I2C1** 地址 0x20（A0/A1/A2 接 GND，可选 0x20–0x27）；
SCL/SDA=GPIO47/46，INT=GPIO48（开漏低有效，10k 上拉）；VCC=3.3 V。TCA9555 无 RESET 引脚
（内部上电复位），原 TCA6424A 的 TCA_RST 上拉已删除。

| 扩展脚 | 功能                             | 方向 | 备注                                             |
| ------ | -------------------------------- | ---- | ------------------------------------------------ |
| P00    | 返回键 BACK                      | 输入 | 10k 上拉，按键到 GND                             |
| P01    | 充电 CHG                         | 输入 | BQ24075 CHG 开漏，10k 上拉                       |
| P02    | 充电 PG                          | 输入 | BQ24075 PGOOD 开漏，10k 上拉                     |
| P03    | AMOLED_IC_OK（可选）             | 输入 | 面板 pin11 TE1/状态；10k 下拉；功能/极性首板实测 |
| P04    | 触摸 RST                         | 输出 | GTW623 RST，10k 下拉；LCD 初始化完成后释放       |
| P05    | SD 检测                          | 输入 | 可选；10k 上拉                                   |
| P06    | PMIC IRQ                         | 输入 | 可选；10k 上拉                                   |
| P07    | USB VBUS 检测（FUSB/HUSB，可选） | 输入 | 可选；VBUS 5 V 经 100k/100k 分压 + 100 nF        |
| P10    | 普通 LED                         | 输出 | 状态指示；低点亮（灌电流）                       |
| P11    | 预留按钮 1                       | 输入 | 10k 上拉，按键到 GND                             |
| P12    | 预留按钮 2                       | 输入 | 10k 上拉，按键到 GND                             |
| P13    | CS43131 RST                      | 输出 | 10k 下拉，3.3 V 驱动                             |
| P14    | CS43131 INT（可选）              | 输入 | 10k 上拉；开漏                                   |
| P15    | CHG_CE                           | 输出 | BQ24075 CE；内部 285k 下拉，低=允许充电，高=禁用 |
| P16    | CHG_EN1                          | 输出 | BQ24075 EN1；内部下拉默认 0                      |
| P17    | CHG_EN2                          | 输出 | BQ24075 EN2；内部下拉默认 0（上电默认 USB100）   |

编码器不再经过扩展器：

| GPIO   | 网络  | 连接                   | 说明                         |
| ------ | ----- | ---------------------- | ---------------------------- |
| GPIO38 | ENC_A | 编码器 A（公共端 GND） | PCNT 正交输入；建议 10k 上拉 |
| GPIO39 | ENC_B | 编码器 B（公共端 GND） | PCNT 正交输入；建议 10k 上拉 |
| GPIO40 | ENC_S | 编码器按压（到 GND）   | 普通输入上拉/消抖            |

注意：TCA9555 上电默认全部为输入；固件初始化时配置方向。**I2C1 仅接 TCA9555**；
三路 I2C 使用各自独立上拉，不允许并线；LP_I2C0 由 MPU6050 + CS43131 共用（不同地址，访问
串行化）。编码器与 MCU 同板直连，单板设计不跨板。

## 5. 电源键与 PWR_HOLD

- 轻触开关一端接 GPIO6、另一端到 GND；GPIO6 使用 MCU 内部上拉，可加小 RC 消抖。
- 短按：休眠/唤醒；GPIO6 是 LP GPIO，可作为低功耗唤醒源。
- 长按：固件释放 GPIO7 `PWR_HOLD`，负载开关/PMIC 断电。
- 开机：按键先使能电源，MCU 启动后把 GPIO7 拉高锁存；硬切断开关仍可独立断电。
- 电池电压经电阻分压接入 GPIO42，确保最高电压 ≤3.3 V。

## 6. 供电、AMOLED、触摸与烧录

### 6.1 AMOLED / BV6820A

- 面板 AM240M450600ZS：VCI 2.7–3.6 V（typ 3.3 V），VDDIO 1.65–3.3 V（本方案接 3.3 V，逻辑兼容），
  ELVDD typ +3.6 V，ELVSS typ −3.6 V；ELVSS 典型电流 72.2 mA（800 nits 60 Hz 白屏）。
- BV6820A：PVIN 3.2–5.0 V，本方案按屏厂参考电路/BV6820A 数据手册接 `+3V3_SYS`（满载须保持
  ≥3.2 V，UVLO 约 2.7–2.8 V）；2.2 µH 电感（Isat ≥1.3 A）+ PVIN/AVDD/OVDD/OVSS 各 10 µF/10 V X5R。
  ENA 由 GPIO19 驱动（100k 下拉默认关断）；SWIRE 直连面板 pin12 与 BV6820A A4，1M 下拉 + TP1；
  默认 OVDD/OVSS ≈ ±3.0 V，首板实测亮度；若需 MCU 驱动 SWIRE，可焊预设的 GPIO57 ↔ SWIRE 0Ω(DNP)
  （2–20 µs 脉冲，25–250 kHz，停止 >100 µs）。
- 上电顺序：3.3 V 稳定 → GPIO19 拉高 ENA → 等 ELVDD/ELVSS 稳定（≥5 ms）→ GPIO14 释放 RESX
  → 等 ≥10 ms → QSPI 初始化（0x11 wait 120 ms，0x29）→ TCA P04 释放 TOUCH_RST → 探测 GTW623；
  关断逆序。无硬件背光 PWM，亮度用 RM690B0 `0x51`。
- 触摸电平按兼容设计自行处理：默认按屏厂参考电路 TP_VDDIO/TP_AVDD=3.3 V、I2C/INT 上拉 3.3 V；
  PCB 在 QSPI FPC 旁预留 1.8V LDO + 4 通道电平转换 footprint 及 0Ω 直通旁路，首板按实测切换。

### 6.2 USB 与烧录（FUSB + HUSB，不再使用 CH343P）

- **FUSB USB-C（调试/烧录/日志）**：`USB1P1_DN/DP`（64-pin 符号 35/36，引脚表 GPIO33/34 焊盘）直接拉到
  独立 USB-C 的 D−/D+，使用 S31 内置 USB Serial/JTAG（`303a:1001`）作控制台/烧录/日志。
  不再放 CH343P、外置 UART USB-C、DTR/RTS 自动下载电路；GPIO58/59 释放为空闲/测试点。
  - USB-C CC1/CC2 各 5.1 kΩ Rd 下拉；D+/D− 预留 ESD 保护（如 USBLC6-2SC6 类）和 0Ω/22Ω 串联位，
    具体串阻/上下拉按乐鑫 WT0132S31-S1 参考设计确认；VBUS 经防反灌/理想二极管并入系统 5V。
  - GPIO37（JTAG_SEL strap）必须 10k 上拉并保持高，复位时不可高阻：选通 FUSB，同时允许
    GPIO54–57 作普通 GPIO/I2S（GPIO57 预留 SWIRE）；GPIO36 按 VDD_SPI strap 保持高。
- **HUSB USB-C（产品口）**：模块专用 `USB_DP/USB_DM`（模块 40/41，不是 GPIO40/41）→ HUSB USB-C；
  用于 UAC2 + CDC + HID + OTA，以及拉 BOOT（GPIO61）+ 复位进入 ROM USB-OTG 下载模式。
- 两路 USB-C 的 CC 均用 5.1 kΩ Rd 下拉；VBUS 通过理想二极管/负载开关防反灌合路，避免同时插入倒灌。
- 可选 VBUS 检测接 TCA9555 P07（FUSB 或 HUSB VBUS 5V 经 100k/100k 分压）。
- 当前 `sdkconfig.defaults.esp32s31` 已是 `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y` 且
  `CONFIG_ESP_CONSOLE_SECONDARY_NONE=y`，主控制台/日志直接走 FUSB，不需要外部 UART 桥；
  GPIO58/59 可只留测试点（ROM 阶段 UART0 仍可能输出少量启动日志，不影响使用）。
- 烧录路径：1) FUSB USB Serial/JTAG（esptool 直接下载/控制台）；2) HUSB ROM USB-OTG（BOOT/复位）。
- 不实现外部 JTAG；GPIO54–57 原为 pad JTAG（MTDO/MTCK/MTDI/MTMS），由 GPIO37 高电平选 FUSB
  后作为普通 GPIO/I2S 使用。

## 7. QSPI / LVGL RGB888 与内部 RAM 预算

- 全屏 450×600×3 B = **810,000 B/帧**。QSPI 80 MHz 四线原始带宽 40 MB/s，全屏理论最短
  20.25 ms（约 49 fps）；60 Hz 全屏需 48.6 MB/s，超过 QSPI 上限，**必须局部刷新**。
- QSPI：SPI2_HOST，`flags.quad_mode=1` 或 `idoc/esp_lcd_rm690b0`（RM690B0 需要 0x02/0x32 四字节帧头，
  通用 `esp_lcd_panel_io_spi` 的 quad_mode 需先核对帧格式）；DMA，`max_transfer_sz` ≥16 KiB，
  队列 2–4，`on_color_trans_done` 回调释放 LVGL flush；屏厂只给 MIPI 初始化序列，需另取 QSPI 序列。
- LVGL：`LV_COLOR_DEPTH 24`；双内部条带 `2×450×8×3 = 21,600 B`；`full_refresh=0`；
  `LV_INV_BUF_SIZE` 64–128；UI 任务固定 CPU0 优先级 2–3，不占 CPU1；flush 与 DMA 异步重叠。
- 内部 SRAM 新增：

| 项目                                           |                           大小 |
| ---------------------------------------------- | -----------------------------: |
| LVGL 双条带（2×450×8×3，内部 DMA 对齐）     |           21,600 B（21.1 KiB） |
| QSPI/esp_lcd 驱动 + DMA 描述符 + 队列预留      |             6,144 B（6.0 KiB） |
| LVGL 核心/输入 + GTW623 + TCA9555 驱动状态预留 |             6,144 B（6.0 KiB） |
| **内部新增合计**                         | **33,888 B（33.1 KiB）** |

当前固件实测基线（LHDC 关闭，LDAC 32 槽）：空闲 `sram_free≈194,335 / largest≈129,024 B`；
SD WAV 96k/24→LDAC 播放 `sram_free≈176,747 / largest≈112,640 B`。扣除显示新增后预计：
空闲 `free≈160 KiB / largest≈93 KiB`，播放 `free≈139 KiB / largest≈77 KiB`，保持最大连续块

> 64 KiB 目标。约束：显示缓冲启动早期一次性分配；初始用 450×8（450×12 预计 largest≈66 KiB，
> 贴近红线）；DMA 缓冲不得放 PSRAM；LHDC 保持默认关闭（开启会多占约 28 KiB 内部静态 RAM）。

- PSRAM（32 MB）：LVGL heap 4 MiB、LVGL 任务栈 16 KiB、可选全屏 RGB888 缓冲 810,000 B（仅截图/转场）；
  显示相关约 4.8 MiB，余量充足。

## 8. 设计检查清单

- [ ] 面板为 QSPI 4-lane（IM[1:0]=10：IM1→+3.3 V，IM0→GND）；**不使用转接板**，主板直放
  51P FPC 座连接面板 51-pin FPC；按屏厂 FPC 图确认座型号/上下接点/补强板。
- [ ] QSPI：GPIO8=CSX(21)、GPIO9=SCL(20)、GPIO10–13=D0–D3(23–26)；CSX 10k 上拉；RESX(GPIO14)
  10k 下拉；TE(pin13)→GPIO15；D4–D7/SDO/SDI_RDX/DCX/MIPI 脚 NC；SCLK/D0–D3 短且等长。
- [ ] AMOLED_EN(GPIO19) 100k 下拉 → BV6820A ENA；BV6820A PVIN=+3V3_SYS≥3.2 V、2.2 µH、
  4×10 µF、SWIRE 1M 下拉 + TP1、GPIO57↔SWIRE 0Ω DNP；确认默认 ±3.0 V 与面板 typ ±3.6 V。
- [ ] VCI/VDDIO=3.3 V 去耦；ELVDD/ELVSS 就近 10 µF；上电时序 ENA→ELVDD/ELVSS→RESX→QSPI 初始化
  →TOUCH_RST→探测 GTW623。
- [ ] 触摸 GTW623 在 51-pin FPC pin44–47/49–50：**专用 I2C0 GPIO16/17 + INT18**、RST=TCA P04；
  触摸上拉/ESD/电平转换 footprint 与 QSPI FPC 座同侧紧靠，TOUCH 走线短且远离 QSPI SCLK；
  默认 3.3V 直连，PCB 预留 1.8V LDO+电平转换 footprint/0Ω 旁路，首板实测切换。
- [ ] TCA9555（TSSOP-24，0x20）16 路全用：**专用 I2C1 GPIO46/47/INT48**，P04 触摸复位、
  P13/P14 CS43131、P15–P17 BQ24075、P03 AMOLED_IC_OK 可选；I2C1/INT 上拉；无 TCA_RST/空闲脚。
- [ ] MPU6050 + CS43131 共用 **LP_I2C0**：GPIO2/3 + MPU INT4（RTCIO；`LP_I2C_NUM_0`，100k 起/
  最高 400k，FIFO 16B），独立 4.7k 上拉 3.3V，不与其它 I2C 并线；CS43131 默认 MCU I2C 配置
  （地址 0x30–0x33，RST/INT=TCA P13/P14），与 MPU 0x68/0x69 不冲突。
- [ ] 编码器 A/B/S 直连 GPIO38/39/40（PCNT + 按键，单板不跨板）；固件默认已改为 38/39/40。
- [ ] I2S1 MCLK=GPIO35（可选）：开发板外接 CS4344 测试用（固件默认启用）；Rev B CS43131 为主机时可悬空。
- [ ] FUSB：USB1P1_DN/DP（64-pin 符号 35/36，GPIO33/34 焊盘）→ FUSB USB-C，ESD/5.1k CC/串阻按参考设计；
  已删除 CH343P、外置 UART USB-C 和 DTR/RTS 电路，GPIO58/59 留测试点/空闲。
- [ ] GPIO37 10k 上拉保持高（选 FUSB 并释放 GPIO54–57）；GPIO36 保持高、GPIO60 保持默认；不拉低 GPIO37。
- [ ] 已删除 TPS61165 背光升压、LEDA/LEDK 和 GPIO57 BL_PWM；亮度由 RM690B0 0x51 控制。
- [ ] QSPI 初始化：不使用转接板，按 `idoc/esp_lcd_rm690b0` 的 RM690B0 QSPI 初始化流程 + 面板规格
  寄存器/上电时序，在 20 MHz 点亮/色条/RGB-BGR 确认，再升 40/60/80 MHz。
- [ ] 内部 SRAM：双条带 21,600 B + 12 KiB 预留；早期分配；LHDC 关闭；播放期实测 `sram_largest`>64 KiB。
- [ ] 性能：LVGL 局部刷新实测 FPS；LDAC 96k + SD 播放时 `sram_largest`、`tx_pkts`、丢包无回退。

## 9. 下一版本（Rev B）review 摘要与工程验证项

### 9.1 本版已落地方案（按用户约束定稿）

- **单板/无转接板**：尽量单板集成、不跨板（上下板/板间连接器暂不考虑）；面板 51-pin FPC 直连主板
  51P FPC 座，不使用任何 QSPI 转接板；QSPI 初始化按 `idoc/esp_lcd_rm690b0` 参考序列 + 面板规格
  寄存器/上电时序，从 20MHz 起调。
- **屏幕**：QSPI 4-lane AM240M450600ZS（RM690B0，450×600 RGB888，IM[1:0]=10），GPIO8–13 + RESX14/TE15/AMOLED_EN19；
  BV6820A 供电；无背光 PWM；LVGL 局部刷新（内部双条带 21,600 B，PSRAM heap 4 MiB）。
- **IO 扩展**：TCA9555 16-bit（专用 I2C1，GPIO46/47/48，0x20），16/16 全用满，无多余引脚。
- **三路 I2C（按模块分组，CS43131 默认 MCU I2C，与 MPU6050 共用）**：
  - I2C0（HP）：GPIO16/17/18 → GTW623 触摸独占（引脚紧邻 QSPI 8–15/19，PCB 靠近 QSPI FPC）；
  - I2C1（HP）：GPIO46/47/48 → TCA9555 独占；
  - LP_I2C0（port 2，`LP_I2C_NUM_0`）：GPIO2/3 + MPU INT4 → **MPU6050 + CS43131 共用**（RTCIO，
    FIFO 16B；MPU 0x68/0x69、CS43131 0x30–0x33；CS43131 RST/INT=TCA P13/P14）。
- **触摸**：按自主兼容设计处理，不再作为用户待确认项——默认按屏厂参考电路 TP_VDDIO/TP_AVDD=3.3V、
  I2C/INT 4.7k 上拉 3.3V；PCB 在 QSPI FPC 旁预留 1.8V LDO+4 通道电平转换 footprint/0Ω 旁路，
  首板按实测切换。
- **机械/控制**：编码器 A/B/S 直连 GPIO38/39/40（同板不跨板，固件默认已设）；GPIO35 可选 I2S1 MCLK
  （开发板 + CS4344 测试）；FUSB 直出 USB-C（无 CH343P/UART0 桥），HUSB 产品口保留；GPIO37 上拉选
  FUSB；GPIO58/59 释放为空闲/测试点。
- **当前引脚统计**：**44 已分配 + 10 空闲 + 8 保留/NC = 62**（GPIO35 可选 I2S1 MCLK）。
- **当前开发板测试固件 override**：没有屏幕阶段，I2S1 输出临时改为 **BCLK=GPIO43 / WS=GPIO44 / DOUT=GPIO45 / MCLK=GPIO35**（全部 <47，方便杜邦线接 CS4344）；正式 Rev B 副机仍为 54/55/56，届时在 menuconfig 或 `sdkconfig.defaults.local` 改回 `CONFIG_MEDIA_I2S_OUT_BCLK/WS/DOUT_GPIO=54/55/56`。

### 9.2 Review 结论与工程验证项（无需用户再决策）

- **已关闭事项**：CS43131 控制方式确定（MCU LP_I2C0，与 MPU6050 共用）；不使用转接板；单板不跨板；
  触摸电平采用兼容设计自主处理；TCA9555 16/16 全用无空余；FUSB/HUSB 双 USB-C 烧录/产品口路径确定。
- **工程验证项**：
  1. QSPI 80MHz GPIO matrix 信号完整性（20/40/60/80MHz 递升；失败降 60/40MHz 或改 I2S 引脚方案）；
     RM690B0 QSPI 4 字节 0x02/0x32 帧头与初始化序列按 `idoc/esp_lcd_rm690b0` 验证。
  2. LP_I2C0 在 GPIO2/3（RTCIO）上的 3.3V 供电域、4.7k 上拉、100k/400k 波形；MPU6050 14-byte 突发读
     与 CS43131 寄存器访问共用总线串行化。
  3. BV6820A 默认 OVDD/OVSS ±3.0V 与面板 typ ±3.6V 的实测亮度/残影；PVIN≥3.2V；SWIRE 面板侧驱动
     与 GPIO57 DNP 备份。
  4. 模块封装焊盘核对：FUSB（USB1P1_DN/DP，64-pin 符号 35/36，引脚表 GPIO33/34 焊盘）、HUSB（模块
     40/41）；51P FPC 座按屏厂 FPC 图确认上下接点。
  5. 固件待办：编码器 Kconfig 38/39/40；I2S1 从机 + CS43131 初始化（MCU I2C）；三路 I2C、GTW623、
     TCA9555、MPU6050、LVGL/QSPI 驱动；LHDC 默认关闭；显示缓冲早期分配后实测 `sram_largest`>64KiB。
