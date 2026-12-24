# QSPI AMOLED / 触摸 / BV6820A / ES8389 / TCA9555 子系统网络表与 BOM 初稿（双板定稿）

> 本文档与 [pinout.xlsx](pinout.xlsx) 和 [companion-board-plan.md](companion-board-plan.md) 保持一致。
> 最终硬件：上下两块 PCB，通过两颗 36P（2×18）0.4mm BTB 连接；BTB-T 在上边，BTB-L 在左边；模组顺时针旋转90°。
> 详细逐脚定义、复位/上下拉说明以 `pinout.xlsx` 为准。

## 1. 子系统范围与最终引脚摘要

- **屏幕**：2.4" AMOLED，450×600 RGB888，RM690B0 / Osptek AM240M450600ZS，QSPI 4-lane（IM[1:0]=10），51P FPC 直连上板 FPC 座（不使用转接板）。
- **QSPI（SPI2 固定 IO_MUX）**：GPIO9–14；RESX=GPIO8；TE=GPIO35；AMOLED_EN=GPIO55。
- **触摸**：GTW623，IIC1（GPIO6/7）+ TOUCH_INT（GPIO5）+ TOUCH_RST（GPIO56）。
- **AMOLED 电源**：BV6820A，ENA=GPIO55，SWIRE 面板 pin12 ↔ BV6820A A4；PVIN=+3V3_DISP。
- **音频**：ES8389，I2S1（GPIO15–19）+ IIC2（GPIO3/4，地址 0x10）+ 耳机座 + 模拟麦。
- **SD 卡**：SDIO GPIO20–25 + SD_CD GPIO57 + +3V3_SD。
- **IO 扩展**：取消上板 I2C IO 扩展；TCA9555（0x20）仅在下板，用 IIC2 + INT GPIO40。
- **IIC**：IIC1 触摸专用（GPIO6/7）；IIC2 其他（GPIO3/4，挂下板 TCA 0x20、QMI8658A 0x6A/0x6B，上板 ES8389 0x10）。
- **GPIO58–61 暂不使用**（原 UART0/BOOT strap；不接 BTB）。

## 2. 子系统框图

```text
上板（背面器件）                         下板（MCU 板）
┌──────────────────────────────┐        ┌──────────────────────────────┐
│ 51P FPC 座 ← 屏幕/触摸排线    │        │ WT0132S31-S1（顺时针旋转90°）│
│ BV6820A（保护/供电/ELVDD/ELVSS）│        │  │
│ GTW623（触摸）                │        │  │
│ SD 卡座                       │        │  │
│ ES8389 + 3.5mm 耳机座 + 模拟麦 │        │  │
│ 上板电源管理（限流/eFuse + LDO）│        │  │
│ BTB-T（上边 36P）             │◄─BTB─►│ BTB-T（上边）                │
│ BTB-L（左边 36P）             │◄─BTB─►│ BTB-L（左边）                │
└──────────────────────────────┘        │ TCA9555(0x20)、QMI8658A(0x6A/6B) │
                                        │ BQ24075、TPS63802、电池座     │
                                        └──────────────────────────────┘
```

## 3. 电源、去耦与上电时序

### 3.1 电源轨

| 电源轨 | 上板路径 | BTB 供电脚 | 供电对象 | 说明 |
|---|---|---|---|---|
| +3V3_DISP | 上板限流/eFuse 600–800mA | BTB-T A15/B15/A16 | BV6820A PVIN、面板 VCI/VDDIO、触摸 TP_AVDD/TP_VDDIO | PVIN 3.2–5.0V，满载≥3.2V；FPC 旁 10µF+0.1µF；全亮 typ 72.2mA@800nits |
| +3V3_AUD | 上板限流/eFuse 300–500mA | BTB-L A13/B13 | ES8389 DVDD/PVDD | 10µF+0.1µF 近端去耦 |
| VSYS_SW | 下板 BQ24075/TPS63802 电源路径 | BTB-L A14 | 上板 TPS7A2033 输入 | 上板 LDO 输入滤波 |
| +3V3_DAC | 上板 TPS7A2033（VSYS_SW → 3.3V） | 上板本地生成 | ES8389 AVDD pin17 | 0.1µF+10µF 近端去耦 |
| +3V3_SD | 上板限流/开关 300mA | BTB-L B14/A15 | microSD 卡座 VCC | 卡座旁 10µF+0.1µF；写峰值 200mA 预留 |
| +3V3_SYS | 下板 TPS63802 升降压 | 下板本地 | S31、TCA9555、QMI8658A、USB 等 | DC-DC 电感/开关节点远离 QMI8658A/晶振 |

### 3.2 BV6820A 关键参数与网络

- ELVDD typ +3.6V / ELVSS typ −3.6V / AVDD typ +3.1V；PVIN 3.2–5.0V；面板全亮 typ 72.2mA@800nits。
- ENA←GPIO55（BTB-T B13；上板 100k 下拉默认关断）。
- SWIRE：面板 pin12 直连 BV6820A A4（1MΩ 下拉 + 测试点）；MCU 默认不驱动。
- L1=2.2µH，10µF×4；PVIN 近端去耦。

### 3.3 上电/复位时序

1. 复位期间：AMOLED_EN 由 100k 下拉保持低（BV6820A 关断）；TOUCH_RST 由 3.3k 下拉保持复位；SD_CD 10k 上拉；GPIO58–61 暂不使用且不接 BTB。
2. +3V3_DISP/+3V3_AUD/+3V3_SD 与 +3V3_DAC 稳定；PVIN 实测≥3.2V。
3. 释放 AMOLED_EN → BV6820A 产生 ELVDD/ELVSS → 释放 LCD_RESX → QSPI 初始化 → 释放 TOUCH_RST。
4. 亮度由 RM690B0 命令 `0x51` 控制；无背光 PWM/升压（已删除相关电路）。

## 4. 屏幕 51-pin FPC 网络表（QSPI 模式）

| 信号/网络 | 连接 | 说明 |
|---|---|---|
| QSPI DQ3 / SPI2_HOLD | GPIO9（BTB-T A5）→ 面板 pin24（D1） | SPI2 IO_MUX 固定组 |
| QSPI CSX / SPI2_CS | GPIO10（BTB-T A6）→ 面板 pin21 | 10k 上拉 |
| QSPI DQ0 / SPI2_D | GPIO11（BTB-T A7）→ 面板 pin18（SDI/RDX） | SDI/SDA |
| QSPI SCL / SPI2_CK | GPIO12（BTB-T A8）→ 面板 pin20 | 80MHz 目标 |
| QSPI DQ1 / SPI2_Q | GPIO13（BTB-T A9）→ 面板 pin19（DCX） | DCX |
| QSPI DQ2 / SPI2_WP | GPIO14（BTB-T A10）→ 面板 pin23（D0） | D0 |
| LCD_RESX | GPIO8（BTB-T A13）→ 面板 pin15 | 10k 下拉；慢速组 |
| LCD_TE | GPIO35（BTB-L A12）← 面板 pin13 | 可选；B12=GND 正对 |
| AMOLED_EN | GPIO55（BTB-T B13）→ BV6820A ENA | 100k 下拉默认关断；慢速组 |
| SWIRE | 面板 pin12 ↔ BV6820A A4 | 1M 下拉 + TP1；MCU 默认不驱动 |
| IM1 / IM0 | IM1=+3.3V；IM0=GND | QSPI 模式 |
| 电源/地 | PVIN=+3V3_DISP；ELVDD/ELVSS/AVDD=面板电源；GND | 具体 FPC pin 以面板 datasheet/原理图为准 |

> 完整 51-pin FPC 其余电源/地/预留脚按屏厂 datasheet 和 PCB 封装核对；51P FPC 座放上板背面。

## 5. QSPI 引脚对应（S31 → 面板）

| S31 GPIO | 功能 | BTB | 面板脚 |
|---|---|---|---|
| GPIO9 | SPI2_HOLD / QSPI DQ3 | BTB-T A5 | pin24（D1） |
| GPIO10 | SPI2_CS / LCD_CSX | BTB-T A6 | pin21 |
| GPIO11 | SPI2_D / QSPI DQ0 | BTB-T A7 | pin18（SDI/RDX） |
| GPIO12 | SPI2_CK / LCD_SCLK | BTB-T A8 | pin20 |
| GPIO13 | SPI2_Q / QSPI DQ1 | BTB-T A9 | pin19（DCX） |
| GPIO14 | SPI2_WP / QSPI DQ2 | BTB-T A10 | pin23（D0） |
| GPIO8 | LCD_RESX | BTB-T A13 | pin15 |
| GPIO35 | LCD_TE | BTB-L A12 | pin13 |
| GPIO55 | AMOLED_EN | BTB-T B13 | BV6820A ENA |

## 6. 触摸 GTW623

- 接口：IIC1（HP I2C0）SCL=GPIO6（BTB-T A3）、SDA=GPIO7（BTB-T A4）；TOUCH_INT=GPIO5（BTB-T B12）；TOUCH_RST=GPIO56（BTB-T A14，GTW623 pin47）。
- 上拉：IIC1 4.7k 上拉到 TP_VDDIO；TOUCH_INT 10k 上拉到 TP_VDDIO；TOUCH_RST 3.3k 下拉。
- 电源：TP_AVDD/TP_VDDIO=+3V3_DISP；预留 1.8V 电平转换 footprint（自行兼容）。
- 与屏幕共用 51P FPC，ESD 靠近 FPC 座。

## 7. ES8389 音频接口

| ES8389 脚 | 信号 | S31 GPIO / BTB | 说明 |
|---|---|---|---|
| pin4 | MCLK | GPIO15 / BTB-L A1 | 24.576/22.5792MHz 两族 |
| pin8 | SCLK | GPIO16 / BTB-L A2 | I2S1 BCLK |
| pin10 | LRCK | GPIO17 / BTB-L A3 | I2S1 WS |
| pin9 | DSDIN | GPIO18 / BTB-L A4 | S31→ES8389 播放数据 |
| pin11 | ASDOUT | GPIO19 / BTB-L A5 | 模拟麦 ADC 回传 |
| pin3 | CCLK | GPIO3 / BTB-T A1 | IIC2 SCL，地址 0x10 |
| pin2 | CDATA | GPIO4 / BTB-T A2 | IIC2 SDA，地址 0x10 |
| pin17 | AVDD | +3V3_DAC（TPS7A2033） | 输入 VSYS_SW 经 BTB-L A14 |
| pin5/6 | DVDD/PVDD | +3V3_AUD（BTB-L A13/B13） | 近端去耦 |

- 3.5mm 耳机座由 ES8389 内置耳放驱动（隔直/滤波/ESD 靠接口）。
- 模拟麦 MIC1P/MIC1N 差分接入 ES8389（偏置/去耦按 ES8389 datasheet）。
- 其余未列引脚按 ES8389 datasheet 与原理图补齐。

## 8. TCA9555 原理图网络表（下板，0x20）

- 总线：IIC2 SCL=GPIO3、SDA=GPIO4；INT→GPIO40（10k 上拉，下板本地）；供电 +3V3_SYS。
- 使用端口：P00=BACK_BTN，P11=BTN1，P12=BTN2，P15=ENC_S，P10=STAT_LED，P07=USB_VBUS_DET，P06=PMIC_IRQ（可选）。
- 空闲：P01–P05、P13、P14、P16、P17。
- 触摸复位已改为 GPIO56 直连，不在 TCA9555 上；编码器 A/B=GPIO38/39 直连，S=编码器按键经 TCA P15。

## 9. I2C 总线分配

| 总线 | GPIO | 器件 | 上拉与地址 |
|---|---|---|---|
| IIC1（触摸专用） | SCL=GPIO6，SDA=GPIO7 | GTW623 触摸 | 上板 4.7k 到 TP_VDDIO；INT=GPIO5 |
| IIC2（其他） | SCL=GPIO3，SDA=GPIO4 | 下板 TCA9555 0x20、QMI8658A 0x6A/0x6B；上板 ES8389 0x10 | 下板主端一组 4.7k；无上板 IO 扩展 |

## 10. 触摸 / 屏幕接口器件 BOM（初稿）

| 位号/类别 | 型号/规格 | 数量 | 说明 |
|---|---|---|---|
| U_MCU | WT0132S31-S1 | 1 | 下板正面 |
| 屏 | AM240M450600ZS / RM690B0 2.4" AMOLED 450×600，QSPI 51P FPC | 1 | 上板正面粘接 |
| U_TOUCH | GTW623 | 1 | 屏幕 FPC 集成/上板 |
| U_PMIC | BV6820A（WLCSP-8B） | 1 | 上板背面 |
| U_AUDIO | ES8389 | 1 | 上板背面 |
| U_TCA | TCA9555（16-bit I2C expander） | 1 | 下板背面，0x20 |
| U_IMU | QMI8658A | 1 | 下板背面，0x6A/0x6B（SA0 strap），无 INT；CS 高选 I2C，SDx/SCx 接 VDDIO/GND |
| U_CHG | BQ24075 | 1 | 下板背面电池管理 |
| U_BUCK | TPS63802 | 1 | 下板背面 3.3V 升降压 |
| U_LDO | TPS7A2033 | 1 | 上板背面 +3V3_DAC |
| BTB-T / BTB-L | 36P（2×18）0.4mm BTB（公母座配对） | 2 对 | 上边/左边；同叠高 |
| FPC | 51P FPC 座 + 排线 | 1 | 上板背面 |
| SD | microSD 卡座 | 1 | 上板背面，SDIO 4-bit |
| J_AUDIO | 3.5mm 耳机座 | 1 | 上板背面 |
| MIC | 模拟麦克风 | 1 | 上板背面，差分接 ES8389 |
| J_SH1 | SH1.0-10P | 1 | 下板正面右侧靠上（2×+5V、2×GND、I2S0+UART1；信号 3.3V） |
| USB | USB-C ×2（FUSB/HUSB） | 2 | 下板底部 |
| Y1 | 32.768 kHz 晶振 | 1 | 下板贴近 S31 |
| L1 | 2.2µH（BV6820A 用） | 1 | 上板背面；按 PMIC datasheet |
| 阻容 | 去耦/上下拉/ESD/滤波 | 若干 | 按各芯片 datasheet 与布局 |

## 11. QSPI / RM690B0 / LVGL RGB888 与内部 RAM 预算

- 显示：2.4" AMOLED 450×600 RGB888（RM690B0 / AM240M450600ZS），QSPI 4-lane（IM[1:0]=10，IM1=+3.3V/IM0=GND），**SPI2 固定 IO_MUX GPIO9–14**；面板线序：GPIO11(DQ0)→pin18(SDI/RDX)、GPIO13(DQ1)→pin19(DCX)、GPIO14(DQ2)→pin23(D0)、GPIO9(DQ3)→pin24(D1)；GPIO10=CSX→pin21、GPIO12=SCLK→pin20；panel pin25/26 NC；80MHz 目标。
- 全屏 450×600×3 = **810,000 B/帧**；80MHz 理论最短约 **20.25ms**（≈49fps），全屏 60Hz 不可达；使用 LVGL 局部刷新 + 面板 GRAM，无需 PSRAM 全屏扫描缓冲。
- 内部 SRAM 双条带 2×450×8×3 = **21,600 B** + 驱动/状态约 12KiB ≈ **33,888 B**；LVGL heap 4MiB、任务栈 16KiB 放 PSRAM；可选全屏截图缓冲 810,000B 放 PSRAM；UI 任务固定 CPU0 低优先级。
- 保留内部连续 arena 给音频编码（播放期间 `sram_largest` 保持 >64KiB，LHDC 默认关闭）。
- 亮度由 RM690B0 命令 `0x51` 控制，无背光 PWM/升压；屏厂若只提供 MIPI 初始化序列，需另取 QSPI 初始化序列（RM690B0 0x02/0x32 等帧头处理按现有驱动方案）。

## 12. 板上位置与板间连接

- 模组顺时针旋转90°：上边对应 BTB-T（GPIO2–14 高速/慢速组 + GPIO55–57 慢速控制；GPIO49–51 空闲），左边对应 BTB-L（GPIO15–25 + GPIO35）。
- 模组 pin28–31 为 GND/3V3/3V3/GND，不收入 BTB，直接接模块电源/地铜皮。
- 射频 ANT（pin63）位于旋转后模组右边靠上，IPEX 外置天线，50Ω 匹配，远离 BTB/金属。
- 上板背面与下板正面对贴；BTB 只做信号/电源连接，机械由外壳+螺丝/螺母承力，BTB 不承受 SD/耳机插拔力。

## 13. 检查清单（画图/打样前）

- [ ] QSPI 用 SPI2 固定 IO_MUX GPIO9–14；面板 pin18/19/23/24 分别接 GPIO11/13/14/9；pin25/26 NC；RESX=GPIO8；TE=GPIO35；AMOLED_EN=GPIO55；TOUCH_RST=GPIO56。
- [ ] 51P FPC 脚位、IM[1:0]=10、FPC 方向与上板正面屏幕粘接一致。
- [ ] BV6820A：ENA 100k 下拉、SWIRE 1M 下拉、PVIN +3V3_DISP ≥3.2V、L1 2.2µH/10µF×4。
- [ ] GTW623：IIC1 GPIO6/7 + INT GPIO5 + RST GPIO56；4.7k/10k 上拉、3.3k 下拉；ESD 靠 FPC。
- [ ] ES8389：I2S1 GPIO15–19、IIC2 GPIO3/4 地址 0x10、AVDD +3V3_DAC、DVDD/PVDD +3V3_AUD、差分 MIC。
- [ ] 模组 pin28–31 直接接电源/地，不收入 BTB；BTB-T/BTB-L 36P（2×18）0.4mm 同叠高。
- [ ] GPIO55/56/57 原 pad JTAG：保持 GPIO37 高/默认 eFuse USB Serial/JTAG；验证复位默认电平（100k/3.3k 下拉、10k 上拉）。
- [ ] GPIO58–61 暂不使用：保持悬空/测试点，不接 BTB；GPIO60/61 strap 默认弱上拉高。
- [ ] IIC1/IIC2 上拉位置、地址无冲突；TCA9555 0x20 与 QMI8658A 0x6A/0x6B（SA0 strap，CS 高选 I2C）在下板；ES8389 0x10 在上板。
- [ ] +3V3_DISP/+3V3_AUD/+3V3_SD 限流与压降；VSYS_SW→TPS7A2033→+3V3_DAC。
- [ ] 首板实测 PVIN、QSPI 80MHz SI、SDIO 3.3V/1.8V 配置、GPIO3–7 HP IIC 波形、IPEX RF。
