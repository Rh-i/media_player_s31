# QSPI AMOLED / 触摸 / BV6820A / TCA9555 子系统原理图网络表 + BOM 初稿

> 依据：`AM240M450600ZS` 规格书（2.4" AMOLED，450×600，RGB888，RM690B0 | GTW623）、
> `BV6820A` 数据手册（SIBO AMOLED PMIC）、ESP32-S31 DS v0.6、TCA9555 数据手册（TI），
> 以及协作者已完成的 CS43131 / BQ24075 分配（沿用）。
> 引脚分配以 [pinout.html](pinout.html) 为准；本文件是画原理图用的网络表初稿。
> 默认假设：**尽量单板集成、不跨板**（上下板/板间连接器暂不考虑）；面板 51-pin FPC 直连主板
> 51P FPC 座，不使用任何 QSPI 转接板。
> 本版把 IO 扩展器从 24-bit TCA6424A 精简为 16-bit TCA9555：QSPI 不再需要 ST7701S 的
> P20–P22 bit-bang，编码器 A/B/S 改直连 MCU GPIO38/39/40（原 LCD 时序脚释放），
> 其余 16 路全部分配到 TCA9555，**没有多余/空闲扩展脚**。
> I2C 分配（按模块分组，CS43131 默认由 MCU I2C 配置）：GTW623 触摸独占 I2C0（GPIO16/17/18，
> 紧邻 QSPI 屏幕）；TCA9555 独占 I2C1（GPIO46/47/48）；MPU6050 + CS43131 共用 LP_I2C0
> （GPIO2/3 + MPU INT4；CS43131 RST/INT=TCA P13/P14，地址 0x30–0x33 与 0x68/0x69 不冲突）。
> 屏幕为 **QSPI 4-lane（IM[1:0]=10）**，直接接 51-pin FPC 的 pin20/21/23–26 等信号。

## 1. 子系统框图

```text
                    +3V3_SYS                         +3V3
                       │                              │
                       ▼                              ├── S31 / TCA9555 / Touch TP_AVDD/TP_VDDIO
              ┌──────────────────┐                    ├── 面板 VCI (pin8) / VDDIO (pin9)
              │ BV6820A (SIBO)   │                    └── 各上拉
              │ PVIN  ENA  SWIRE │
              │  │     ▲     ▲     │
              │  ▼     │     │     │
              │ ELVDD ─┼─────┼─────┼────────► 面板 pin5/6
              │ ELVSS ─┼─────┼─────┼────────► 面板 pin2/3
              └────────┼─────┼─────┘
                       │     └── 面板 pin12 SWIRE + TP1 + 1M 下拉（GPIO57 仅预留 DNP 0Ω）
                       │
      S31 GPIO19 ──────┘ AMOLED_EN（100k 下拉，默认关断）

      S31 SPI2_HOST（GPIO matrix，目标 80 MHz，4-lane）
        GPIO8  CSX ─┐
        GPIO9  SCLK ├─ QSPI ──► 面板 RM690B0（IM1=1, IM0=0 → IM[1:0]=10）
        GPIO10 D0   │
        GPIO11 D1   │
        GPIO12 D2   │
        GPIO13 D3  ─┘
        GPIO14 RESX ── 面板 pin15（10k 下拉）
        GPIO15 TE   ◄── 面板 pin13（撕裂同步，可选）
        TCA P03 IC_OK ◄── 面板 pin11 TE1/状态（可选，待屏厂确认）

      S31 I2C0（GPIO16/17）+ INT GPIO18 ── 面板 51-pin FPC 内触摸 GTW623（pin44–47/49/50）
         （触摸 I2C/INT 引脚紧邻 QSPI 屏幕引脚，PCB 与 QSPI FPC 同侧就近布线）
      S31 I2C1（GPIO46/47）+ INT GPIO48 ── TCA9555 专用总线（0x20，16 路全用满）
      S31 LP_I2C0（GPIO2/3）+ INT GPIO4 ── MPU6050 专用总线（RTCIO 脚，独立 I2C）
      TCA9555 ── P00–P02 电源状态 / P03 AMOLED_IC_OK / P04 TOUCH_RST /
                 P05–P07 SD_CD/PMIC_IRQ/USB_VBUS_DET / P10 LED / P11–P12 BTN1–2 /
                 P13–P14 CS43131 / P15–P17 BQ24075 CE/EN1/EN2
      S31 GPIO38/39/40 ── 编码器 A/B/S 直连（PCNT + GPIO 按键）
```

本屏幕为 AMOLED 自发光：**删除原 TPS61165 背光升压、10 µH 电感、肖特基二极管、LEDA/LEDK、
GPIO57 BL_PWM 以及 ST7701S 3-line SPI 初始化**；亮度由 RM690B0 命令 `0x51` 控制。

## 2. 电源、去耦与上电时序

### 2.1 电源轨

| 电源轨 | 供给 | 去耦/备注 |
|---|---|---|
| +3V3_SYS | U_PMIC BV6820A PVIN | 3.3 V 稳定轨（来自电源子系统 3.3 V 升降压；BV6820A 要求 3.2–5.0 V，3.3 V 轨须保证满载 ≥3.2 V）；PVIN 就近 10 µF/10 V X5R 0402 + 0.1 µF |
| +3V3 | 面板 VCI（pin8）、VDDIO（pin9）、触摸 TP_AVDD（pin50）、TP_VDDIO（pin49，默认 3.3V、预留 1.8V，见第 4 节）、TCA9555 VCC、各上拉 | 面板 VCI 2.7–3.6 V typ 3.3 V；VDDIO 1.65–3.3 V，本方案接 3.3 V（逻辑电平 3.3 V）；面板近端 10 µF + 2×0.1 µF |
| ELVDD | BV6820A OVDD → 面板 pin5/6 | 默认 +3.0 V±1%，最大 100 mA（OVDD）；10 µF 就近到 GND |
| ELVSS | BV6820A OVSS → 面板 pin2/3 | 默认 −3.0 V±1%（可调 −0.6…−4.6 V），最大 100 mA；10 µF 就近到 GND |
| AVDD | BV6820A AVDD → 测试点 TP_AVDD_IC | 默认 +3.1 V±1%，最大 20 mA；10 µF 到 GND，面板侧无此脚（按屏厂参考电路只留 TP） |
| GND | 面板 FPC 多个地脚、BV6820A AGND、TCA9555、触摸、去耦 | 完整地平面；BV6820A LX/电容环路面积最小 |

- 面板电流参考：ELVSS typ 72.2 mA（800 nits、60 Hz 白屏）；OVDD/OVSS 每路最大 100 mA。
  +3V3_SYS 需为 AMOLED 留出峰值余量（建议显示支路按 ≥300–500 mA 能力设计，实测白屏最大亮度校准）。
- 面板 VCI 与 VDDIO 都接 3.3 V 时，S31/TCA9555 的 3.3 V GPIO 与 RM690B0 电平兼容。
- 触摸电平按兼容设计自主处理：默认按屏厂参考电路将 TP_AVDD/TP_VDDIO、I2C/INT 上拉接 3.3 V
  （面板 VDDIO 允许 1.65–3.3 V），同时在 QSPI FPC 旁预留 1.8 V LDO + 4 通道电平转换 footprint
  与 0Ω 直通旁路，首板按触摸实测选择贴装（见第 4 节）。

### 2.2 上电/初始化时序

1. +3V3_SYS / +3V3 上电；TCA9555 端口默认输入；`LCD_RESX`（GPIO14，10 kΩ 下拉）、
   `TOUCH_RST`（TCA P04，10 kΩ 下拉）保持低；`AMOLED_EN`（GPIO19，100 kΩ 下拉）为低，
   BV6820A 关闭；SWIRE 由 1 MΩ 下拉为低。
2. S31 复位释放，配置 I2C1（GPIO46/47）和 GPIO48，初始化 TCA9555（独立总线）：保持 AMOLED_EN=0、
   LCD_RESX=0、TOUCH_RST=0、P10 LED 默认灭、P13 CS43131_RST=0、P15 CHG_CE 默认允许充电；
   P03 配输入；配置 LP_I2C0（GPIO2/3，RTCIO）用于 MPU6050 并配置 GPIO4 中断；编码器
   GPIO38/39/40 配置为 PCNT/输入。
3. 等 3.3 V 稳定后，S31 GPIO19 拉高 `AMOLED_EN`，使能 BV6820A。按 BV6820A 时序，ENA 后
   约 4 ms 内建立 AVDD/OVDD/OVSS（默认 ±3.0 V）；SWIRE 由面板侧设定（见第 6 节），
   若面板侧未驱动导致 BV6820A 停在 standby，按第 6.3 节 GPIO57 备份方案处理。
4. 等 ELVDD/ELVSS 稳定后（建议 ≥5 ms，实测按屏厂要求），S31 GPIO14 拉高 `LCD_RESX`，
   延时 ≥10 ms 后通过 QSPI 发送 RM690B0 初始化序列（SLP_OUT 0x11 后等待 120 ms，再 DISP_ON 0x29）；
   初始化与 QSPI 帧格式见第 7 节。
5. 最后 TCA P04 拉高 `TOUCH_RST`，延时后通过 I2C0（GPIO16/17）探测 GTW623，初始化触摸驱动并打开
   GPIO18 中断。
6. 亮度用 RM690B0 命令 `0x51`（0x00–0xFF；典型初始化 0xFF）；建议初始化画面完成后再拉满亮度，
   避免开机闪屏。无外部背光 PWM。
7. 关断顺序：发送 DISP_OFF/SLP_IN → 拉低 GPIO14 `LCD_RESX` → 拉低 GPIO19 `AMOLED_EN` 关闭
   BV6820A → 关触摸/扩展器。不要只在面板断电时向 QSPI/触摸输入高电平。

> 规格书要求逻辑电源关闭时不要给输入信号。单 3.3 V 轨同时给 S31/面板/TCA 供电时，S31 复位期间
> 引脚高阻、TCA9555 默认输入、CSX 10 kΩ 上拉，满足上电约束；`MTP`（pin41）按规格书悬空或接 GND，
> 正常使用不要接电源。

## 3. 屏幕 51-pin FPC 网络表（QSPI 模式）

连接器：AM240M450600ZS 为 **51-pin 信号 FPC**（引脚号按面板规格书第 4 节 1–51；另有机械/屏蔽焊盘
以屏厂 FPC 图为准）。**不使用转接板**：主板直接放置 51P 0.5 mm FPC 座连接面板 FPC，
按屏厂 FPC 图确认座型号、上/下接点方向、补强板和金手指面。触摸信号已在这 51 pin 中，
**没有独立 6-pin 触摸座**。

| FPC 脚 | 面板信号 | 网络名 | 连接/去向 | 备注 |
|---:|---|---|---|---|
| 1 | GND | `GND` | GND | |
| 2 / 3 | ELVSS | `ELVSS` | BV6820A OVSS（B3）+ 10 µF 就近到 GND | −3.0 V 默认（面板 typ −3.6 V，见 6.3） |
| 4 | GND | `GND` | GND | |
| 5 / 6 | ELVDD | `ELVDD` | BV6820A OVDD（A1）+ 10 µF 就近到 GND | +3.0 V 默认（面板 typ +3.6 V，见 6.3） |
| 7 | GND | `GND` | GND | |
| 8 | VCI | `+3V3_LCD` | +3.3 V；近端 10 µF + 0.1 µF | 面板模拟/驱动电源 2.7–3.6 V |
| 9 | VDDIO | `+3V3_LCD` | +3.3 V；近端 0.1 µF | 逻辑接口电源 1.65–3.3 V（本方案 3.3 V） |
| 10 | GND | `GND` | GND | |
| 11 | TE1 | `AMOLED_IC_OK`（可选） | TCA9555 P03（经 10 kΩ 下拉；可选） | 规格书称 IC Status active reporting pin；如不用则 NC，功能/极性首板实测 |
| 12 | SWIRE | `AMOLED_SWIRE` | BV6820A SWIRE（A4）+ R9 1 MΩ 下拉 + TP1；GPIO57 预留 DNP 0Ω | 面板侧输出直连 A4；MCU 默认不驱动 |
| 13 | TE | `LCD_TE` | S31 GPIO15（输入） | 撕裂同步输出，可选 |
| 14 | GND | `GND` | GND | |
| 15 | RESX | `LCD_RESX` | S31 GPIO14（直接输出）+ 10 kΩ 下拉 GND | 低有效复位；MCU 复位期间保持低 |
| 16 | GND | `GND` | GND | |
| 17 | SDO | — | NC / 测试点 | QSPI 只写不读，无需 MISO |
| 18 | SDI_RDX | — | NC / 测试点 | QSPI 模式下不使用独立 SDI/RDX |
| 19 | DCX | — | NC / 测试点 | QSPI 无 DCX |
| 20 | SCL | `LCD_SCLK` | S31 GPIO9（SPI2_HOST） | QSPI 时钟；可选 22–33 Ω 串阻；目标 80 MHz |
| 21 | CSX | `LCD_CSX` | S31 GPIO8（SPI2_HOST）+ 10 kΩ 上拉到 3.3 V | QSPI 片选，低有效；可选 22–33 Ω 串阻 |
| 22 | GND | `GND` | GND | |
| 23 | D0 | `LCD_D0` | S31 GPIO10（SIO0） | QSPI 四线数据 0；可选 22–33 Ω 串阻 |
| 24 | D1 | `LCD_D1` | S31 GPIO11（SIO1） | QSPI 四线数据 1；可选 22–33 Ω 串阻 |
| 25 | D2 | `LCD_D2` | S31 GPIO12（SIO2） | QSPI 四线数据 2；可选 22–33 Ω 串阻 |
| 26 | D3 | `LCD_D3` | S31 GPIO13（SIO3） | QSPI 四线数据 3；可选 22–33 Ω 串阻 |
| 27–30 | D4–D7 | — | NC / 测试点 | QSPI 4-lane 不使用；保留供 8080/RGB 备选不贴 |
| 31 | GND | `GND` | GND | |
| 32 | IM1 | `LCD_IM1` | 直接接 VDDIO / +3.3 V | **QSPI 必须 IM1=1**；就近硬连接，不串阻 |
| 33 | IM0 | `LCD_IM0` | 直接接 GND | **QSPI 必须 IM0=0 → IM[1:0]=10**；就近硬连接 |
| 34 | GND | `GND` | GND | |
| 35–39 | CLKP/CLKN/D0P/D0N | — | NC / 测试点 | MIPI 差分线，QSPI 不使用 |
| 40 | GND | `GND` | GND | |
| 41 | MTP | `MTP` | 悬空或 0Ω 到 GND（默认 NC/TP） | 规格书：正常状态保持 open 或接 GND；勿接电源 |
| 42 / 43 | GND | `GND` | GND | |
| 44 | TP-SDA | `TOUCH_SDA` | S31 GPIO17（专用 I2C0 SDA）+ 独立上拉 | 紧邻 QSPI FPC；见第 4 节电平确认 |
| 45 | TP-SCL | `TOUCH_SCL` | S31 GPIO16（专用 I2C0 SCL）+ 独立上拉 | 紧邻 QSPI FPC |
| 46 | TP-INT | `TOUCH_INT` | S31 GPIO18 + 10 kΩ 上拉（按触摸 IO 轨） | 与 QSPI 屏幕引脚相邻 |
| 47 | TP-RESET | `TOUCH_RST` | TCA9555 P04 + 10 kΩ 下拉 GND | 低有效；LCD 初始化完成后释放 |
| 48 | GND | `GND` | GND | |
| 49 | TP-VDDIO | `+3V3_TP`（默认 3.3V，预留 1.8V） | +3.3 V 默认；PCB 预留 1.8 V + 电平转换 footprint，见第 4 节 | 规格书标 1.8 V；按屏厂参考电路默认 3.3 V、首板实测选择 |
| 50 | TP-AVDD | `+3V3_TP` | +3.3 V；0.1 µF + 4.7 µF 就近 | 触摸模拟电源 3.3 V |
| 51 | GND | `GND` | GND | |

### 3.1 QSPI 引脚对应（S31 → 面板）

| S31 | 网络 | 面板脚 | 说明 | S31 | 网络 | 面板脚 | 说明 |
|---|---|---|---|---|---|---|---|
| GPIO8 | `LCD_CSX` | 21 CSX | SPI2_HOST，GPIO matrix | GPIO12 | `LCD_D2` | 25 D2 | SIO2 |
| GPIO9 | `LCD_SCLK` | 20 SCL | SPI2_HOST，目标 80 MHz | GPIO13 | `LCD_D3` | 26 D3 | SIO3 |
| GPIO10 | `LCD_D0` | 23 D0 | SIO0 | GPIO14 | `LCD_RESX` | 15 RESX | 直接 GPIO + 10k 下拉 |
| GPIO11 | `LCD_D1` | 24 D1 | SIO1 | GPIO15 | `LCD_TE` | 13 TE | 可选撕裂同步输入 |
| GPIO19 | `AMOLED_EN` | — | → BV6820A ENA（100k 下拉） | TCA P03 | `AMOLED_IC_OK` | 11 TE1 | 可选状态输入 |

- 走线：CSX/SCLK/D0–D3 尽量短、等长（组内差 ≤5 mm 量级）、参考完整地平面；SCLK 两侧可加地线，
  串联 22–33 Ω 电阻位默认 0 Ω 按实测贴装；远离 BV6820A LX/电感开关节点、触摸和音频模拟区。
- S31 的 SPI2 IOMUX 20–25 已被 SD 占用，52–57 已被 UART1/I2S1 占用，因此 QSPI 走 GPIO matrix
  （GPIO8–13）。原 LCD 并行 IOMUX 引脚 GPIO33–36、40、43–45、57 释放为空闲/备用；GPIO16–18 重新
  分配给 GTW623 触摸 I2C0/INT（紧邻 QSPI 屏幕引脚，便于与 QSPI FPC 同侧就近出线）。

## 4. 触摸 GTW623（与屏幕共用 51-pin FPC，紧邻 QSPI 屏幕）

- 触摸 IC：**GTW623**（面板规格书 Driver IC | TP IC = `RM690B0 | GTW623`）；不再使用旧方案的
  FT5316/CST128 与独立 6-pin FPC。触摸信号在 51-pin FPC 的 pin44–47、49、50。
- 连接（**专用 I2C0，不与其他模块共享**）：
  - `TOUCH_SDA` = 面板 pin44 ↔ S31 GPIO17（I2C0 SDA），`TOUCH_SCL` = 面板 pin45 ↔ S31 GPIO16（I2C0 SCL）；
  - `TOUCH_INT` = 面板 pin46 ↔ S31 GPIO18（可选 10 kΩ 上拉到触摸 IO 轨；开漏/低有效按 GTW623 手册确认）；
  - `TOUCH_RST` = 面板 pin47 ↔ TCA9555 P04，10 kΩ 下拉 GND；TCA 上电默认输入，复位保持低；
  - `TP_AVDD` = 面板 pin50 → +3.3 V（0.1 µF + 4.7 µF 就近）。
- **靠近 QSPI 屏幕的布局要求**：触摸 I2C0/INT 已放在 GPIO16/17/18（紧挨 QSPI GPIO8–15 与
  AMOLED_EN GPIO19）；PCB 上把 51-pin QSPI FPC 座、触摸上拉电阻、ESD/电平转换和去耦集中放在
  面板连接器一侧，`TOUCH_SCL/SDA/INT/RESET` 沿 QSPI FPC 旁短距离走线，避免跨板绕行或经过
  MCU 另一侧。I2C/INT 与 QSPI SCLK/D0–D3 平行走线时保持间距（SCLK 两侧包地，交叉尽量垂直），
  避开 BV6820A LX/SWIRE 开关节点；触摸上拉靠近面板 FPC 端而不是 MCU 端。
- **触摸电平兼容设计（自行处理，不作为外部待确认项）**：规格书表 4 标注 TP-SDA/SCL/INT/RESET 为
  “for TP 1.8V”、TP-VDDIO 为 “Logic power for TP 1.8V”，屏厂参考电路则把 TP_VDDIO（pin49）、
  TP_AVDD（pin50）和 I2C 上拉接 +3V3。PCB 默认按参考电路设计：TP_VDDIO/TP_AVDD=3.3 V、I2C/INT
  4.7 kΩ 上拉到 3.3 V，直连 S31（I2C0/INT，GPIO16/17/18）；同时在 QSPI FPC 旁预留 1.8 V LDO +
  4 通道双向电平转换（TXS0104E 类）footprint 及 0Ω 直通旁路。首板先按 3.3 V 直连验证触摸 ID/坐标，
  如该批次须 1.8 V 则改贴 1.8 V/电平转换，不改主线序。
- 固件上电在 LCD 初始化完成后释放 P04，延时后扫描 I2C0（GPIO16/17）地址/ID 并加载 GTW623 驱动；
  I2C0 仅接 GTW623（实际地址以扫描为准）。

## 5. TCA9555 原理图网络表（U_TCA，16-bit，16 路全用满）

选型：**TCA9555PWR**（TSSOP-24；或同系列 TCA9555 封装，下单前核对库存/封装）。
**TCA9555 独占 I2C1（GPIO46/47 + INT GPIO48），不与 MPU6050/触摸共享总线**。
I2C1 地址：**A0/A1/A2 接 GND → 0x20**（可选 0x20–0x27）。TCA9555 没有 RESET 引脚
（内部上电复位），原 TCA6424A 的 `TCA_RST` 上拉删除。
选择 16-bit 的原因：QSPI 直驱后不再需要 ST7701S 的 3 线 SPI（P20–P22），编码器 A/B/S 又迁到
MCU GPIO38/39/40 直连，其余信号正好 16 路，**TCA9555 全部用完，无多余扩展脚**。

### 5.1 IC 引脚（TSSOP-24）

| 脚 | 名称 | 网络/连接 | 备注 |
|---:|---|---|---|
| 1 | INT | `TCA_INT` | S31 GPIO48；10 kΩ 上拉 3.3 V；开漏低有效 |
| 2 | A1 | GND | 地址 0x20 |
| 3 | A2 | GND | 地址 0x20 |
| 4 | P00 | `BACK_BTN`（输入） | 10 kΩ 上拉 3.3 V；按键另一端 GND |
| 5 | P01 | `CHG_IN`（输入） | BQ24075 CHG 开漏，10 kΩ 上拉 3.3 V；低=充电中，高阻=充满/禁用/无输入 |
| 6 | P02 | `PG_IN`（输入） | BQ24075 PGOOD 开漏，10 kΩ 上拉 3.3 V；低=有效输入（USB 已接） |
| 7 | P03 | `AMOLED_IC_OK`（输入，可选） | 面板 pin11 TE1/状态；10 kΩ 下拉 GND（不用时保持低）；功能/极性首板实测 |
| 8 | P04 | `TOUCH_RST`（输出） | 10 kΩ 下拉 GND；连面板 51-pin FPC pin47（GTW623 RST，低有效） |
| 9 | P05 | `SD_CD`（输入，可选） | 10 kΩ 上拉 3.3 V；卡座检测到 GND |
| 10 | P06 | `PMIC_IRQ`（输入，可选） | 10 kΩ 上拉 3.3 V；开漏输入 |
| 11 | P07 | `USB_VBUS_DET`（输入，可选） | FUSB/HUSB USB-C VBUS 5 V 经 100 kΩ/100 kΩ 分压（约 2.5 V）+ 100 nF 到 GND |
| 12 | GND | GND | 地平面 |
| 13 | P10 | `STAT_LED`（输出） | +3.3 V → 470 Ω–1 kΩ → LED 阳极，LED 阴极 → P10（灌电流，低点亮） |
| 14 | P11 | `BTN1`（输入） | 10 kΩ 上拉 3.3 V；按键到 GND |
| 15 | P12 | `BTN2`（输入） | 10 kΩ 上拉 3.3 V；按键到 GND |
| 16 | P13 | `CS43131_RST`（输出） | 10 kΩ 下拉 GND；3.3 V 直接驱动 CS43131 RESET |
| 17 | P14 | `CS43131_INT`（输入，可选） | 10 kΩ 上拉 3.3 V；CS43131 INT 开漏 |
| 18 | P15 | `CHG_CE`（输出） | BQ24075 CE；内部 285 kΩ 下拉，默认低=允许充电；高=禁用 |
| 19 | P16 | `CHG_EN1`（输出） | BQ24075 EN1；内部下拉默认 0 |
| 20 | P17 | `CHG_EN2`（输出） | BQ24075 EN2；内部下拉默认 0（上电默认 USB100） |
| 21 | A0 | GND | 地址 0x20 |
| 22 | SCL | `I2C1_SCL` | S31 GPIO47；4.7 kΩ 上拉 3.3 V（TCA9555 专用总线） |
| 23 | SDA | `I2C1_SDA` | S31 GPIO46；4.7 kΩ 上拉 3.3 V（TCA9555 专用总线） |
| 24 | VCC | +3.3 V | 0.1 µF 去耦；P 口输出电平 3.3 V |

> 表中 `P00–P07` = 数据手册 P0_0–P0_7，`P10–P17` = P1_0–P1_7。

### 5.2 三路 I2C 分配（按模块分组；MPU6050 + CS43131 共用 LP_I2C0）

S31 有 **3 个硬件 I2C 控制器**：HP I2C0、HP I2C1、LP_I2C0（LP I2C，端口号
`LP_I2C_NUM_0` = 2，仅支持 RTCIO GPIO0–7）。分配如下：

| 总线 | 控制器 / 端口 | SCL / SDA / INT | 模块 | 说明 |
|---|---|---|---|---|
| I2C0 | HP I2C0（port 0） | SCL=GPIO16 / SDA=GPIO17 / INT=GPIO18 | GTW623 触摸 | 独占总线；紧邻 QSPI 屏幕引脚（GPIO8–15/19），PCB 靠近 QSPI FPC；4.7 kΩ 上拉到触摸 IO 轨（默认 3.3V，1.8V 预留见第 4 节） |
| I2C1 | HP I2C1（port 1） | SCL=GPIO47 / SDA=GPIO46 / INT=GPIO48 | TCA9555 | 独占总线；16/16 全用；4.7 kΩ 上拉 3.3 V |
| LP_I2C0 | LP I2C（port 2，`LP_I2C_NUM_0`） | SCL=GPIO2 / SDA=GPIO3 / INT=GPIO4 | **MPU6050 + CS43131（共用）** | RTCIO 引脚（仅 GPIO0–7 可用）；4.7 kΩ 上拉 3.3 V；建议 100 kHz 起、最高 400 kHz；MPU 地址 0x68/0x69、CS43131 地址 0x30–0x33 不冲突；CS43131 默认由 MCU I2C 配置，RST/INT=TCA P13/P14 |

LP_I2C0 固件注意点：

- `i2c_master_bus_config_t.i2c_port = LP_I2C_NUM_0`，`lp_source_clk = LP_I2C_SCLK_XTAL`
  （或 `LP_I2C_SCLK_DEFAULT`，S31 默认 XTAL 40 MHz）；GPIO2/3 必须由 `rtc_gpio`/LP GPIO matrix 路由，
  不可换到 GPIO8+（非 RTCIO）；外部 4.7 kΩ 上拉到 3.3 V，确认 RTCIO 供电域为 3.3 V（WT0132S31-S1
  3.3 V IO）。
- LP I2C FIFO 为 16 byte（HP I2C 更长）：MPU6050 一次 14 byte 突发读可放下，超过 16 byte 的
  事务拆分为多次；LP 驱动不支持从机模式（这里只作主机）。
- LP_I2C0 由 MPU6050 与 CS43131 共用：两器件地址不同（MPU 0x68/0x69；CS43131 0x30–0x33，按
  ADDR 脚配置），访问需串行化（I2C 总线锁）；CS43131 I2C 控制电压按 3.3V 设计；CS43131 复位
  TCA P13、中断 TCA P14 不变；初始化顺序建议先 TCA 释放 CS43131_RST，再枚举/配置 CS43131，
  同时轮询 MPU6050。
- I2C0/I2C1/LP_I2C0 三路各自独立上拉，禁止互相并线；中断脚 GPIO18 / GPIO48 / GPIO4 均按输入/中断
  处理。

### 5.3 编码器直连（不再占扩展器）

| S31 GPIO | 网络 | 连接 | 说明 |
|---|---|---|---|
| GPIO38 | `ENC_A` | 编码器 A（公共端 GND） | PCNT 正交计数（GPIO matrix）；内部/外部上拉按编码器类型 |
| GPIO39 | `ENC_B` | 编码器 B（公共端 GND） | PCNT 正交计数 |
| GPIO40 | `ENC_S` | 编码器按压（到 GND） | 普通输入 + 上拉/消抖 |

原 LCD 时序脚释放的连续 GPIO38/39/40 用于编码器直连，既解决 TCA 轮询丢步风险，又让
TCA9555 的 16 路能完全容纳剩余低速信号；原 GPIO16–18 让给 GTW623 触摸（贴近 QSPI 屏幕）。
按单板原则，编码器与 MCU 同板直连，不考虑跨板。

### 5.4 编程/软件注意点

- TCA9555 寄存器（命令字节）：输入端口 0x00/0x01，输出端口 0x02/0x03，极性 0x04/0x05，
  方向配置 0x06/0x07（0=输出，1=输入；bit 按 P00–P07 / P10–P17 排列）。
- 按键/开漏输入仍使用外部 10 kΩ 上拉，不依赖芯片内部弱上拉；输出脚上电默认输入，固件初始化后再
  配置方向。P04/P13 由 10 kΩ 下拉保持低；P10 LED 低点亮，默认配置输出高（灭）。
- 初始化：P04=0（触摸复位保持）、P10=1（LED 灭）、P13=0（CS43131 复位保持）、P15=0（允许充电）、
  P16/P17=0（默认 USB100）；P03/P05/P06/P07/P11/P12/P14 配输入。等待 S31 释放 LCD_RESX 并完成
  QSPI 初始化后再把 P04 置 1。
- **QSPI 初始化不走 TCA9555**：RM690B0 初始化由 S31 SPI2_HOST 在 GPIO8–13 直发；ST7701S
  3-line SPI bit-bang 已删除。
- I2C1 仅接 TCA9555，不与其他模块共享；TCA9555 INT 为开漏低有效。
- CS43131 默认走 MCU I2C：与 MPU6050 共用 LP_I2C0（GPIO2/3），地址 0x30–0x33；其 RESET/INT 仍由
  TCA9555 P13/P14 控制，I2S1 从机数据/时钟接 GPIO54/55/56。

## 6. BV6820A AMOLED PMIC 网络表（替换 TPS61165 背光）

型号：**BV6820AWBC**，WLCSP-8B，1.978 × 0.838 mm（焊接/布局需按数据手册 page 15 封装尺寸；
下单前核对封装/钢网/回流工艺）。输入 3.2–5.0 V，单电感 SIBO 输出 AVDD / OVDD / OVSS。

### 6.1 引脚网络

| 球号 | 名称 | 网络/连接 | 默认/备注 |
|---|---|---|---|
| A1 | OVDD | `ELVDD`（面板 pin5/6）+ 10 µF/10 V X5R 到 GND | +3.0 V±1%，最大 100 mA；面板 typ +3.6 V |
| A2 | AVDD | `AVDD`（测试点 TP_AVDD_IC）+ 10 µF/10 V X5R 到 GND | +3.1 V±1%，最大 20 mA；面板 FPC 无 AVDD 脚 |
| A3 | ENA | `AMOLED_EN` ← S31 GPIO19；100 kΩ 下拉 GND | 高有效；上电默认关断 |
| A4 | SWIRE | `AMOLED_SWIRE` ← 面板 pin12；1 MΩ 下拉 GND + TP1；GPIO57 预留 DNP 0Ω | 单线设置，见 6.3 |
| B1 | PVIN | `+3V3_SYS` + 10 µF/10 V X5R + 0.1 µF 到 GND | 输入范围 3.2–5.0 V；3.3 V 轨满载须 ≥3.2 V |
| B2 | LX | 2.2 µH 电感 L1（其余端按 BV6820A 典型 SIBO 接法） | 电感参考 HTEH2012FE-2R2MSR（2.0×1.2 mm，Isat 1.3 A，DCR 210 mΩ） |
| B3 | OVSS | `ELVSS`（面板 pin2/3）+ 10 µF/10 V X5R 到 GND | −3.0 V±1%；可调 −0.6…−4.6 V；面板 typ −3.6 V |
| B4 | AGND | GND（底部/AGND 焊盘就近接地） | 大面积完整地 |

- 输入/输出电容：C1(PVIN)、C2(AVDD)、C3(OVDD)、C4(OVSS) 各 **10 µF/10 V X5R 0402**
  （参考 GRM155R61A106ME11 或同规格）；尽量贴近各球放置。
- 按 BV6820A 数据手册/屏厂参考电路：SWIRE 1 MΩ 下拉 GND；ENA 加下拉（本方案 100 kΩ 确保
  复位/MCU 高阻时关断）。
- 若系统同时有稳定 5 V 轨且走线方便，BV6820A PVIN 也可接 5 V（输入端电压更高、余量更大）；
  本方案默认按屏厂参考电路接 `+3V3_SYS`，因为电池模式没有 5 V 轨。

### 6.2 上电/关断

- 上电：+3V3_SYS 稳定 → ENA=High（GPIO19）→ 约 4 ms 内 AVDD/OVDD/OVSS 建立到默认值 →
  LCD_RESX 释放并初始化 RM690B0。
- 关断：RM690B0 发 DISP_OFF/SLP_IN → RESX 拉低 → ENA 拉低（GPIO19）→ BV6820A 按内部时序放电关闭。
- UVLO：PVIN 下降约 2.7 V（上升约 2.8 V）关断；因此 +3V3_SYS 必须保持 ≥3.2 V 且不能跌落。

### 6.3 SWIRE / 输出电压注意点（设计注意）

- **面板规格书 vs BV6820A 默认值**：BV6820A 默认 OVDD/OVSS 为 ±3.0 V（±1%），AVDD +3.1 V；
  面板规格书 ELVDD/ELVSS 典型值为 ±3.6 V（ELVDD 2.0–6.0 V，ELVSS −4.7…−0.4 V）。
  使用默认 ±3.0 V 通常能点亮，但亮度/寿命/残影需按屏厂确认；若屏厂要求 ±3.6 V，需按 BV6820A
  12.3 节通过 SWIRE 配置 OVSS（−3.6 V 对应脉冲设置以数据手册表为准）并确认 OVDD 固定 3.0 V 是否满足。
- **SWIRE 驱动来源**：屏厂参考电路/面板规格将面板 pin12 SWIRE 直接连到 BV6820A A4，并由
  R9 1 MΩ 下拉到 GND；面板规格书把 pin12 标为输出（O，“Swire protocol setting pin of Power IC”），
  因此正常由面板侧产生 SWIRE 信号，**MCU 默认不驱动**。
- 若实测面板侧不驱动 SWIRE，或需要 MCU 动态设置 OVSS，则 PCB 已预留的 GPIO57 ↔ SWIRE 的
  **0 Ω（DNP）** 可焊上，由 GPIO57 按 BV6820A 时序驱动：逻辑高 ≥1.2 V、低 ≤0.4 V，脉冲高/低
  各 2–20 µs，频率 25–250 kHz，停止间隔 >100 µs（数据手册 TSTOP 有 100 µs 规格，设计留余量）；
  注意不要与面板侧输出同时强驱动。GPIO57 原为背光 PWM/pad JTAG MTMS，需 GPIO37 保持高使
  USB2JTAG 选 FUSB 后才可作为普通 GPIO。
- 布局：C1 贴 PVIN（B1），C2/C3/C4 分别贴 AVDD/OVDD/OVSS，L1 贴 LX（B2）；
  LX、ELVDD、ELVSS 大电流回路短粗，SW 节点铜皮尽量小；远离触摸 FPC、QSPI SCLK、CS43131 模拟区、
  RF 天线；底部 AGND 充分过孔到完整地平面。

## 7. QSPI / RM690B0 / LVGL RGB888 刷新方案

### 7.1 控制器与总线参数

| 项目 | 配置 |
|---|---|
| SPI 主机 | `SPI2_HOST`（GPSPI2）；与 MSPI Flash/PSRAM 不冲突 |
| 引脚 | CSX=GPIO8，SCLK=GPIO9，D0=GPIO10，D1=GPIO11，D2=GPIO12，D3=GPIO13（SPI2 GPIO matrix） |
| 模式 | QSPI 4-lane：命令/参数单线，像素 4 线；RM690B0 使用专用 4 字节帧头 0x02/0x32（参考 `idoc/esp_lcd_rm690b0`） |
| 时钟 | 目标 80 MHz（S31 GPSPI2 上限 80 MHz）；首板 20→40→60→80 MHz 递增验证；失败降 60/40 MHz，或改 SPI2 IOMUX 52–57（需迁移音频/UART，不首选） |
| 控制脚 | RESX=GPIO14（推挽输出，10k 下拉）；TE=GPIO15（输入/可选中断）；AMOLED_EN=GPIO19（推挽输出，100k 下拉）；DCX 不使用 |
| 颜色 | RGB888（24-bit，3 B/像素）；面板像素格式命令 0x3A 配 RGB888；首板用纯红/绿/蓝/白条确认 RGB/BGR 字节序 |
| 驱动 | 优先 `idoc/esp_lcd_rm690b0`（已适配 RM690B0 的 0x02/0x32 4 字节 QSPI 帧头）或自定义 panel IO；通用 `esp_lcd_panel_io_spi` 的 `quad_mode=1` 仅可用于普通 QSPI LCD，需核对是否能产生 RM690B0 帧头后再采用。SPI2 DMA，`max_transfer_sz` ≥ 16 KiB，队列深度 2–4；`on_color_trans_done` 回调置 `lv_disp_flush_ready` |

### 7.2 带宽与刷新率

- 450 × 600 × 3 B = **810,000 B/帧**（RGB888）。
- QSPI 80 MHz × 4 bit 原始带宽 **40 MB/s**（未计 4 字节帧头/命令开销）：
  - 全屏理论最短 810,000 / 40,000,000 = **20.25 ms** → 约 **49 fps** 上限；
  - 60 Hz 全屏需要 810,000 × 60 = **48.6 MB/s**，超过 QSPI 原始带宽，**全屏 60 Hz 不可能**；
  - 60/40 MHz 时全屏理论上限约 37 / 24.7 fps。
- 因此软件必须用 **LVGL 局部刷新（partial refresh）**：只传脏矩形；面板 GRAM 以 60 Hz 自刷新，
  QSPI 只更新变化区域；TE（GPIO15）可用于关键动画帧同步。正常 UI（时钟/进度条/文字/按钮）
  等效流畅；全屏转场会受 ~49 fps 上限约束。这是 RGB888 + QSPI 80 MHz 的物理上限。

### 7.3 LVGL 与任务配置

- LVGL `LV_COLOR_DEPTH 24`（3 B/像素）；`full_refresh=0`；`LV_INV_BUF_SIZE` 64–128 合并脏区；
  `LV_DISP_DEF_REFR_PERIOD` ≈16 ms。
- 双内部条带缓冲 `2 × 450×8×3 = 21,600 B`（DMA 对齐、内部 RAM）；`flush_cb` 用 QSPI DMA 异步发送，
  DMA 完成回调通知 `lv_disp_flush_ready`；下一帧渲染与上一帧 DMA 重叠。
- UI 任务固定 CPU0、优先级 2–3（低于 USB/音频关键任务），不占 CPU1（LDAC 96k 编码在 CPU1）；
  ISR 内不做 LVGL/渲染。QSPI DMA 完成后只做回调/唤醒。
- LVGL heap 4 MiB 放 PSRAM；字体/图片资源放 Flash 只读或 PSRAM；LVGL 任务栈 16 KiB 放 PSRAM
  （`CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY=y` 已开启）。QSPI DMA 缓冲必须在内部 RAM，
  不能直接用 PSRAM 做 DMA 源。
- 可选全屏 RGB888 缓冲 810,000 B 放 PSRAM（仅截图/转场用；正常局部刷新不需要全屏 MCU 帧缓冲）。
- 初始化序列：不使用转接板，主板直接连接 51-pin FPC；QSPI 初始化参考 `idoc/esp_lcd_rm690b0`
  的 RM690B0 QSPI 初始化流程（含 0x3A 像素格式、0x36 MADCTL、0xFE/0x2A/0x2B 窗口与时序及
  0x02/0x32 4 字节 QSPI 帧头），面板规格书的 MIPI 初始化命令（0xFE/0x2A/0x2B/0x35/0x51/0x11/0x29）
  作为寄存器/上电时序参考（0x11 后 wait 120 ms，0x29 开显示）。首板 20 MHz 先验证 ID/色条/RGB-BGR，
  再逐级升 40/60/80 MHz。

## 8. 内部 RAM 与 PSRAM 预算（QSPI RGB888）

### 8.1 当前固件实测基线（LHDC 关闭，LDAC 32 槽）

| 状态 | sram_free | 最大连续块 sram_largest |
|---|---:|---:|
| LDAC 连接/空闲（未播放 SD） | ≈194,335 B（189.8 KiB） | ≈129,024 B（126.0 KiB） |
| SD WAV 96k/24 → LDAC 96k/24 播放中 | ≈176,747 B（172.6 KiB） | ≈112,640 B（110.0 KiB） |

（含 16 KiB `media_io` 缓冲和 24 KiB LDAC slot arena；若打开 `CONFIG_USBPODS_ENABLE_LHDC=y`，
Rust LHDC 会额外占约 25 KiB IRAM + 约 3 KiB data/bss，显示版本建议保持 LHDC 关闭，除非实测确认余量。）

### 8.2 新增显示相关分配

| 项目 | 规格 | 大小 | 位置 |
|---|---|---:|---|
| LVGL 双条带刷新缓冲 | 2 × 450×8×3 B RGB888，DMA 对齐 | **21,600 B（21.1 KiB）** | 内部 SRAM |
| QSPI/esp_lcd 驱动 + DMA 描述符 + 队列预留 | SPI2_HOST + panel/io 结构 | 6,144 B（6.0 KiB） | 内部 SRAM |
| LVGL 核心/显示/输入 + GTW623 + TCA9555 + MPU6050 + 三路 I2C 驱动状态预留 | 静态/堆结构 | 6,144 B（6.0 KiB） | 内部 SRAM |
| **显示内部新增合计** | — | **33,888 B（33.1 KiB）** | 内部 SRAM |
| LVGL 任务栈 | 16 KiB | 16,384 B（16 KiB） | PSRAM |
| LVGL heap | 4 MiB | 4,194,304 B（4 MiB） | PSRAM |
| 可选全屏 RGB888 缓冲 | 450×600×3 B | 810,000 B（791 KiB） | PSRAM（非必需） |

预期内部余量（显示缓冲在启动早期一次性分配并常驻）：

| 状态 | 预计 sram_free | 预计最大连续块 sram_largest |
|---|---:|---:|
| 显示就绪 + LDAC 连接空闲 | ≈160 KiB | ≈93 KiB |
| 显示 + SD WAV→LDAC 96k/24 播放 | ≈139 KiB | ≈77 KiB |

目标：播放期间最大连续块仍 > 64 KiB（约 13 KiB 余量）。注意：

1. 显示内部缓冲必须在首次 BT/LDAC arena 和 `media_io` 打开之前分配，之后不释放，避免碎片。
2. 推荐初始用 **450×8** 双条带；若改 450×12（2×16,200 = 32,400 B，内部合计约 44.7 KiB），
   预计播放期最大连续块约 66 KiB，贴近 64 KiB 红线；450×16（43,200 B）更紧。先上板实测再决定。
3. QSPI DMA 条带必须是内部 DMA 内存（`heap_caps_aligned_alloc` + `MALLOC_CAP_INTERNAL |
   MALLOC_CAP_DMA`）；PSRAM 仅放 LVGL heap/任务栈/可选全屏缓冲。
4. PSRAM 32 MB 充裕：显示相关约 4.8 MiB（不含可选全屏）+ 现有音频/媒体 PSRAM ≈0.13 MiB。

## 9. BOM 初稿（仅本子系统；阻容数量按 1 套估算）

| 位号 | 型号/参数 | 封装 | 数量 | 备注 / LCSC 参考 |
|---|---|---|---:|---|
| U_TCA | TCA9555PWR | TSSOP-24 | 1 | 16-bit 扩展器，16 路全用满；下单前核对库存/封装 |
| U_PMIC | BV6820AWBC | WLCSP-8B 1.978×0.838 | 1 | AMOLED PMIC；封装/工艺按数据手册确认 |
| J_LCD | 51P 0.5 mm FPC 座（直连面板 FPC，不使用转接板） | 51P FPC | 1 | 按屏厂 FPC 图确认座型号、上下接点、补强板方向 |
| L1 | 2.2 µH，Isat ≥1.3 A，DCR ≈210 mΩ | 2.0×1.2 mm | 1 | BV6820A 电感（HTEH2012FE-2R2MSR 或同规格） |
| C_PMIC ×4 | 10 µF/10 V X5R | 0402 | 4 | PVIN/AVDD/OVDD/OVSS（GRM155R61A106ME11 等） |
| C_PMIC_VIN | 0.1 µF/16 V X7R | 0402 | 1 | PVIN 高频去耦 |
| C_LCD | 10 µF/10 V X5R | 0805 | 1 | 面板 +3V3 VCI 储能 |
| C_LCD2/3 | 0.1 µF/16 V X7R | 0402/0603 | 2 | 面板 VCI/VDDIO |
| C_TP | 4.7 µF/10 V X5R | 0805 | 1 | 触摸 TP_AVDD/TP_VDDIO 储能 |
| C_TP2/3 | 0.1 µF/16 V X7R | 0402/0603 | 2 | 触摸电源去耦 |
| C_TCA | 0.1 µF/16 V X7R | 0402/0603 | 1 | TCA9555 VCC 去耦 |
| C_TCA2 | 4.7 µF/10 V X5R | 0805 | 1 | 3.3 V 储能 |
| R_ENA | 100 kΩ | 0402/0603 | 1 | AMOLED_EN 下拉（默认关断） |
| R_SWIRE | 1 MΩ | 0402/0603 | 1 | SWIRE 下拉（无屏防漏电） |
| R_SWIRE0 | 0 Ω DNP | 0402 | 1 | 可选 GPIO57 ↔ SWIRE（仅 MCU 驱动 SWIRE 时焊） |
| R_LCD_RST | 10 kΩ | 0402/0603 | 1 | LCD_RESX 下拉 GND |
| R_LCD_CS | 10 kΩ | 0402/0603 | 1 | QSPI CSX 上拉 3.3 V（MCU 复位时屏不选中） |
| R_QSPI_SER | 22–33 Ω ×6（默认 0 Ω 占位） | 0402 | 6 | CSX/SCLK/D0–D3 串阻预留 |
| R_TP_SDA/SCL | 4.7 kΩ ×2（长线可 2.2 kΩ） | 0402/0603 | 2 | 触摸专用 I2C0 上拉（GPIO16/17，靠近 QSPI FPC 座；默认 3.3V；若改 1.8V 电平方案则改 2.2k 到 1.8V） |
| R_TP_INT | 10 kΩ | 0402/0603 | 1 | 触摸 INT（GPIO18）上拉到触摸 IO 轨 |
| R_TP_RST | 10 kΩ | 0402/0603 | 1 | TOUCH_RST 下拉 GND |
| R_I2C1 | 4.7 kΩ ×2 | 0402/0603 | 2 | TCA9555 专用 I2C1 上拉（GPIO46/47） |
| R_IMU_SDA/SCL | 4.7 kΩ ×2 | 0402/0603 | 2 | MPU6050 + CS43131 共用 LP_I2C0 上拉（GPIO2/3，RTCIO 供电域，3.3V） |
| R_IMU_INT | 10 kΩ（可选） | 0402/0603 | 1 | MPU6050 INT（GPIO4）上拉（开漏时用） |
| R_TCA_INT | 10 kΩ | 0402/0603 | 1 | TCA_INT 上拉 |
| R_BTN_PU | 10 kΩ ×8 | 0402/0603 | 8 | BACK/CHG/PG/SD_CD/PMIC_IRQ/BTN1/BTN2/CS43131_INT 上拉 |
| R_TCA_PD | 10 kΩ ×2 | 0402/0603 | 2 | P03 AMOLED_IC_OK、P13 CS43131_RST 下拉 |
| R_ENC_PU | 10 kΩ ×3（可选） | 0402/0603 | 3 | 编码器 A/B/S（GPIO38/39/40）上拉，MCU 内部上拉也可但外部更稳 |
| R_CS_RST | 10 kΩ | 0402/0603 | 1 | CS43131_RST 下拉（TCA P13） |
| R_CS_INT | 10 kΩ | 0402/0603 | 1 | CS43131_INT 上拉（TCA P14，若用） |
| R_LED | 470 Ω–1 kΩ | 0402/0603 | 1 | 状态 LED 限流 |
| R_VBUS1/2 | 100 kΩ ×2 | 0402/0603 | 2 | FUSB/HUSB VBUS_DET 分压（可选） |
| C_VBUS | 100 nF | 0402 | 1 | USB_VBUS_DET 滤波（可选） |
| LED | 普通贴片 LED | 0603 | 1 | 状态指示（TCA P10 灌电流） |
| TP | 测试点 | — | 若干 | 3V3、GND、LCD_RESX、LCD_CSX/SCLK/D0–D3、AMOLED_EN、SWIRE/TP1、ELVDD、ELVSS、TOUCH_*（I2C0 GPIO16/17/18）、TCA_INT、I2C1、LP_I2C0（GPIO2/3/4）、AVDD |

已删除（相对 480×854 RGB565 方案）：TPS61165（U_BL）、10 µH 背光电感、MBR0540/SS24 二极管、
R_SET 10 Ω、背光 CIN/COUT/COMP 电容、40-pin FPC 座、独立 6-pin 触摸 FPC 座、R_D15PU、
ST7701S 用 R_LCD_CS/SCL/SDA、RGB 控制线 R_HS/VS/DE/PCLK 串阻，以及原 8-bit RGB 并行数据线网络。
本版进一步将 **TCA6424A（24-bit）换为 TCA9555（16-bit）**：删除 TCA6424A、其 32-pin 封装、
`TCA_RST` 上拉以及 P20–P22/P26–P27 空闲下拉；编码器从扩展器迁到 S31 GPIO38/39/40 直连。
三路 I2C 按模块分组：I2C0（GPIO16/17/18）→ GTW623 独占，I2C1（GPIO46/47/48）→ TCA9555 独占，
LP_I2C0（GPIO2/3 + INT4）→ MPU6050 + CS43131 共用（CS43131 默认由 MCU I2C 配置，地址 0x30–0x33）。
触摸电平默认按 3.3V 直连设计，PCB 已预留 1.8V LDO+电平转换 footprint/0Ω 旁路，首板按实测切换。

## 10. 板上位置 / 板间连接器（暂不跨板）

- **当前按单板集成设计，上下板拆分和板间连接器暂不考虑；尽量不跨板**。S31、TCA9555、BV6820A、
  MPU6050、CS43131、CST/触摸、编码器、USB 等都放在同一主板上，面板通过 51-pin FPC 直连主板
  FPC 座；不使用任何转接板。
- 布局要求：
  - 51P QSPI FPC 座与触摸上拉/ESD/电平转换足迹并排放在面板一侧，TOUCH I2C0/INT（GPIO16/17/18）
    沿 FPC 同侧短距离走线；QSPI SCLK/D0–D3 短且等长，SCLK 两侧包地，远离触摸线。
  - BV6820A 的 L1、四颗 10 µF 电容贴近 PMIC 与 ELVDD/ELVSS 引脚；LX/ELVDD/ELVSS 回路短粗，
    远离 QSPI/触摸/CS43131 模拟区/RF 天线。
  - I2C0/I2C1/LP_I2C0 三路分别就近放置自己的 4.7k 上拉；LP_I2C0（MPU6050 + CS43131）靠近
    MPU6050/CS43131；TCA9555 靠近按键/状态与 TCA 侧走线。
  - VCI/VDDIO/TP 电源去耦贴近 FPC 座；IM1→+3.3V、IM0→GND 就近硬连接。

## 11. 检查清单（画图/打样前）

- [ ] 单板设计、不跨板；不使用任何转接板，主板直接放置 51P 0.5 mm FPC 座连接面板 51-pin FPC
      （座型号/上下接点/补强板方向按屏厂 FPC 图确认）。
- [ ] 面板 pin32 IM1 直接接 VDDIO(+3.3 V)，pin33 IM0 直接接 GND；pin41 MTP 悬空或 0Ω 到 GND，不接电源。
- [ ] QSPI：GPIO8=CSX(pin21)、GPIO9=SCL(pin20)、GPIO10–13=D0–D3(pin23–26)；D4–D7/SDO/SDI_RDX/DCX/
      MIPI 差分脚 NC；CSX 10k 上拉，RESX(GPIO14) 10k 下拉；TE(pin13)→GPIO15 可选；AMOLED_EN(GPIO19)
      100k 下拉，接 BV6820A ENA。
- [ ] 面板 VCI(pin8)=3.3 V，VDDIO(pin9)=3.3 V（≤3.3 V 允许）；ELVDD/ELVSS 接 BV6820A OVDD/OVSS 并各有
      10 µF 就近去耦；AVDD 测试点/10 µF 按数据手册。
- [ ] BV6820A PVIN=+3V3_SYS（满载 ≥3.2 V，需实测），2.2 µH/Isat≥1.3 A，四颗 10 µF/10 V X5R，
      1 MΩ SWIRE 下拉 + TP1，GPIO57↔SWIRE 0Ω DNP 预留；核对默认 ±3.0 V 与面板 typ ±3.6 V，
      确认 SWIRE 由面板侧还是 MCU 驱动。
- [ ] 上电时序：AMOLED_EN(GPIO19) 在 3.3 V 稳定后拉高 → 等 ELVDD/ELVSS 稳定 → LCD_RESX(GPIO14) 释放
      → QSPI 初始化 → TOUCH_RST(TCA P04) 释放 → 探测 GTW623；关断逆序。
- [ ] 触摸共用 51-pin FPC：pin44 SDA→GPIO17、pin45 SCL→GPIO16、pin46 INT→GPIO18、pin47 RESET→TCA P04、
      pin50 TP_AVDD=3.3 V；触摸为 **专用 I2C0**，上拉/ESD/电平转换 footprint 与 QSPI FPC 座同侧紧靠，
      TOUCH 走线与 QSPI FPC 同组短距离布线并远离 SCLK；默认 3.3V 直连，PCB 预留 1.8V LDO+电平转换
      footprint/0Ω 旁路，首板按实测切换。
- [ ] TCA9555 地址 0x20（A0/A1/A2 接地），**专用 I2C1（GPIO46/47 + INT48）**，上拉/INT 上拉，输入脚
      10k 上拉，P04 触摸复位 10k 下拉，P03 AMOLED_IC_OK 可选下拉，P07 USB_VBUS_DET 可选，
      P13/P14→CS43131，P15–P17→BQ24075；16 路已全部用满，无空闲扩展脚。
- [ ] MPU6050 + CS43131 共用 **LP_I2C0**：SCL=GPIO2、SDA=GPIO3、MPU INT=GPIO4（RTCIO，仅 GPIO0–7
      可用；i2c_port=LP_I2C_NUM_0，100k 起/最高 400k，FIFO 16B）；独立 4.7k 上拉到 3.3V，不与其它
      I2C 并线；CS43131 默认由 MCU I2C 配置（地址 0x30–0x33，RST/INT=TCA P13/P14），与 MPU 0x68/0x69
      共存。
- [ ] 编码器 A/B/S 直连 S31 GPIO38/39/40（PCNT + 按键，同板不跨板）。
- [ ] 已删除 TPS61165/背光升压与 GPIO57 BL_PWM；亮度通过 RM690B0 0x51 控制。
- [ ] QSPI 初始化：不使用转接板，按 RM690B0 QSPI 参考初始化（`idoc/esp_lcd_rm690b0`）与面板规格寄存器/
      上电时序在 20 MHz 点亮/色条/RGB-BGR 确认，再升 40/60/80 MHz。
- [ ] 内部 SRAM 预算：双条带 2×450×8×3 = 21,600 B 内部 DMA + 约 12 KiB 预留；显示缓冲早期分配；
      LHDC 保持默认关闭；播放期间实测 `sram_largest` > 64 KiB。
- [ ] LVGL 使用局部刷新（全屏 RGB888 理论 ~49 fps @80 MHz，不可能全屏 60 Hz）；测 UI FPS 以及
      LDAC 96k + SD 播放时 `sram_largest`/`tx_pkts`/丢包计数。

## 12. QSPI 屏幕设计 review（2026-12-20）

| # | 检查项 | 结论 / 处理 |
|---:|---|---|
| 1 | 接口与引脚 | RM690B0 QSPI 4-lane 引脚与面板 51-pin FPC 一致（CSX=21、SCL=20、D0–D3=23–26）；IM1=32→+3.3 V、IM0=33→GND（IM[1:0]=10）；D4–D7/SDO/SDI_RDX/DCX/MIPI 差分脚悬空。**不使用转接板**，直接 51-pin FPC 到主板 51P FPC 座。 |
| 2 | GPIO matrix 80 MHz | S31 的 SPI2 IOMUX 20–25 被 SD 占用、52–57 被音频/UART 占用，所以 QSPI 走 GPIO matrix GPIO8–13。首板从 20/40/60 MHz 递升到 80 MHz；SCLK/D0–D3 短走线、可选 22–33 Ω 串阻；不稳定时降 60/40 MHz 或改 IOMUX 52–57（需迁移音频）。 |
| 3 | 驱动帧格式 | RM690B0 QSPI 需要专用 4 字节 0x02/0x32 帧头，通用 `esp_lcd_panel_io_spi` 的 quad_mode **不保证**直接兼容；采用 `idoc/esp_lcd_rm690b0` 或自定义 panel IO，并先以低时钟验证 ID/色条。 |
| 4 | 初始化序列 | 不使用转接板；直接以 `idoc/esp_lcd_rm690b0` 的 QSPI 初始化序列 + 面板规格书 MIPI 寄存器/上电时序（0xFE/0x2A/0x2B/0x35/0x51/0x11/0x29）适配，20 MHz 起调。 |
| 5 | 触摸电平 | 自行按兼容设计处理：默认按屏厂参考电路 TP_VDDIO/TP_AVDD=3.3 V、I2C 4.7k 上拉 3.3 V；QSPI FPC 旁预留 1.8V LDO + 4 通道电平转换 footprint/0Ω 旁路，首板按实测切换（不作为外部待确认项）。 |
| 6 | PMIC 电压/SWIRE | BV6820A 默认 OVDD/OVSS ±3.0 V，面板 typ ±3.6 V；SWIRE 由面板 pin12 驱动（直连 A4，R9 1M 下拉+TP1），若面板不驱动导致 standby，可用 DNP 0Ω 改 GPIO57 驱动。PVIN=+3V3_SYS 须保证 ≥3.2 V，上电时序 ENA→ELVDD/ELVSS→RESX→QSPI 初始化→TOUCH_RST。 |
| 7 | 背光/亮度 | AMOLED 自发光，已删 TPS61165/L1/D1/LEDA/LEDK/BL_PWM；亮度用 RM690B0 0x51 命令，无 GPIO57 PWM 需求。 |
| 8 | IO 扩展器精简 | QSPI 释放 TCA6424A 的 P20–P22；编码器迁 GPIO38/39/40 直连 PCNT 后，其余信号正好 16 路，改用 **TCA9555（P00–P07/P10–P17 全用满，无空余脚）**；不再使用 P23–P27 及 TCA_RST。 |
| 11 | 三路 I2C / 触摸靠近屏幕 | 三路硬件 I2C：I2C0（GPIO16/17/18）→ GTW623 独占（引脚紧邻 QSPI 8–15/19，布局与 QSPI FPC 同侧）；I2C1（GPIO46/47/48）→ TCA9555 独占；LP_I2C0（GPIO2/3 + INT4，RTCIO）→ **MPU6050 + CS43131 共用**（地址 0x30–0x33 / 0x68–0x69 不冲突，CS43131 默认 MCU I2C 配置，RST/INT=TCA P13/P14）；LP_I2C FIFO 16B、100k 起/最高 400k 待上板验证。 |
| 12 | 固件/验证待办 | 三路 I2C 已有明确归属；固件待办：编码器 Kconfig 38/39/40、I2S1 从机 + CS43131 初始化、三路 I2C/GTW623/TCA9555/MPU6050 驱动、LVGL/QSPI 驱动；上板实测 LP_I2C0 波形、QSPI 80MHz SI 与 RAM。 |
| 9 | RAM 与带宽 | 全屏 RGB888 810,000 B/帧，80 MHz 理论 20.25 ms/帧（~49 fps），60 Hz 全屏不可达；必须 LVGL 局部刷新。内部新增双条带 2×450×8×3=21,600 B + 12 KiB 预留 = 33,888 B，预计播放期 `sram_largest≈77 KiB`（>64 KiB），LHDC 保持关闭。 |
| 10 | 机械/连接器/单板 | 面板 51-pin FPC 同时包含 QSPI、电源和 GTW623 触摸（pin44–47/49/50），无独立 6-pin 触摸座；不使用转接板，主板直放 51P FPC 座（型号/触点方向按屏厂 FPC 图确认）。**单板集成、尽量不跨板**，上下板/板间连接器暂不考虑。 |

Review 结论：按“**不使用转接板、尽量单板不跨板、CS43131 默认 MCU I2C 且与 MPU6050 共用、触摸电路自主处理**”
的约束复核后，QSPI 4-lane RGB888 方案无阻断性冲突；全部引脚/三路 I2C/TCA9555/FUSB/HUSB 已定稿到文档。
剩余为工程验证项：QSPI 80MHz matrix 信号完整性、LP_I2C0 在 RTCIO 上的 100k/400k 波形、BV6820A
默认 ±3.0V 与面板 typ ±3.6V 的实际亮度表现；触摸采用 3.3V 默认+1.8V 预留兼容设计，不需要额外输入。
