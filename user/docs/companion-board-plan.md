# ESP32-S31 双板 2.4" QSPI AMOLED 硬件方案（定稿）

> **最终方案状态：已定稿（2026-12-22）**。完整引脚表、BTB 脚位、上下板连接、复位/上拉说明见
> [pinout.xlsx](pinout.xlsx)；屏幕/触摸/ES8389/BV6820A 网络表与 BOM 见
> [screen-subsystem-schematic.md](screen-subsystem-schematic.md)。本文件为双板硬件方案总览。

## 1. 总体结构

- **两块 PCB，约 38 × 51 mm**：下板为 MCU / 接口 / 电源板，上板为 2.4" AMOLED 屏幕载板；两板正面/背面正面对贴，通过 **两颗 36P（2×18）0.4 mm BTB** 连接。
- **模组方向**：WT0132S31-S1 在下板正面居中靠上，**顺时针旋转 90°**：
  - 上边：原左侧 pin1–16（EN、IO0–IO14）
  - 左边：原下侧 pin17–32（IO15–19、SD_D0–SD_CMD、pin28–31 电源/地、IO35）
  - 下边：原右侧 pin33–48（USB_DP/DM、USB1P1_DN/DP=GPIO33/34、IO36–48）
  - 右边：原上侧 pin64–49（GND、ANT、GND、IO61…IO49）
- **BTB 位置**：**BTB-T 在上边**，**BTB-L 在左边**；两颗均为 36P、2×18、0.4 mm。
- **高速/慢速布线规则**：
  - 高速信号（QSPI6、IIC1/IIC2、I2S1、SDIO）**一信号一 GND**：A 排放信号，B 排正对 GND。
  - ≤1 kHz 慢速信号集中在 BTB-T 列 12–14，并用列 11 整列 GND 与高速组隔离。
- **模组电源脚**：pin28=GND、pin29=3V3、pin30=3V3、pin31=GND，共 4 脚**不收入 BTB**，直接接模组电源/地铜皮。
- **取消上板 IO 扩展芯片**：AMOLED_EN/TOUCH_RST/SD_CD 改为 S31 raw GPIO，经 BTB-T 慢速组直连上板。
- **射频**：模组 pin63=ANT；顺时针旋转 90° 后位于模组右边靠上（右边 pin64→49 的第 2 脚），经 IPEX 外置天线同轴引出，做 50 Ω 匹配并远离 BTB/金属。

## 2. 引脚预算与最终分配

### 2.1 统计

- 62 GPIO：**42 已分配（跨板 BTB 28 + 下板本地 14）+ 12 空闲 + 8 保留/NC**。
- 模组 64 物理脚 = 54 GPIO + 10 专用脚（pin1 EN；pin28/31/62/64 GND；pin29/30 3V3；pin33 USB_DP；pin34 USB_DM；pin63 ANT）。
- **GPIO58–61 暂不使用**（保留 UART0/BOOT strap 说明，不接 BTB、不安排外设）。
- 保留：GPIO26–32（内部 Flash）、GPIO41（NC）。

### 2.2 跨板 BTB（28 根 raw GPIO）

| 连接器 | 位置/规格 | 信号组成 | 电源 / GND |
|---|---|---|---|
| **BTB-T** | 上边，36P（2×18）0.4mm | 高速 10：IIC2 GPIO3/4（A1/A2）、IIC1 GPIO6/7（A3/A4）、QSPI6 GPIO9–14（A5–A10）；慢速 6：SW_WAKE GPIO2（A12）、TOUCH_INT GPIO5（B12）、LCD_RESX GPIO8（A13）、AMOLED_EN GPIO55（B13）、TOUCH_RST GPIO56（A14）、SD_CD GPIO57（B14） | +3V3_DISP×3（A15/B15/A16）；GND×17 |
| **BTB-L** | 左边，36P（2×18）0.4mm | I2S1 GPIO15–19（A1–A5）、SDIO GPIO20–25（A6–A11）、LCD_TE GPIO35（A12） | +3V3_AUD×2（A13/B13）、VSYS_SW（A14）、+3V3_SD×2（B14/A15）；GND×19 |

完整逐列 A/B 脚表见 `pinout.xlsx` 的 **BTB-T_上边36P / BTB-L_左边36P / BTB汇总**。

### 2.3 下板本地（14 根）

| GPIO | 功能 | 说明 |
|---|---|---|
| 0 / 1 | 32.768 kHz 晶振 XTAL_32K_N/P | 贴 MCU，短且包地 |
| 33 / 34 | FUSB USB1P1_DN/DP（模组 pin35/36） | USB Serial/JTAG 烧录/日志；不作普通 GPIO |
| 38 / 39 | 编码器 A/B（PCNT 正交输入） | 下板正面靠边 |
| 40 | TCA9555 INT（下板本地） | 10k 上拉，不经 BTB |
| 42 | BAT_ADC = ADC1_CH0_N | 1S 电池分压 100k/100k + 0.1µF；量程约≤2.1V，按实测校准 |
| 43–48 | SH1.0-10P 外部 I2S0 + UART1 | 43=I2S0_MCLK，44=BCLK，45=WS，46=DIN，47=UART1_TX，48=UART1_RX；下板正面右侧靠上 |
| —（模组 pin33/34） | HUSB USB_DP/DM | 独立 USB 2.0 OTG PHY，不占 GPIO |

### 2.4 空闲 / strap / 暂不使用

- 空闲：GPIO36/37（strap）、GPIO49–54（49–53 clean HP；54 原 pad JTAG MTDO），不接 BTB。
- **暂不使用**：GPIO58（原 UART0_TXD0）、GPIO59（原 UART0_RXD0）、GPIO60（boot strap，默认弱上拉高）、GPIO61（download strap，默认弱上拉高）；均不接 BTB。
- **GPIO55/56/57**：原 pad JTAG MTCK/MTDI/MTMS；默认 eFuse 的 JTAG 源为 **USB Serial/JTAG（FUSB）**，pad JTAG 未启用；需保持 GPIO37 高电平（本板 10k 上拉），不使用 pad JTAG。内部弱上/下拉（典型约 45 kΩ）复位默认关闭，不能依赖内部上下拉；复位默认由外部电阻决定（AMOLED_EN 100k 下拉、TOUCH_RST 3.3k 下拉、SD_CD 10k 上拉）。

## 3. 上板内容（屏幕板）

- 正面：2.4" AMOLED（Osptek AM240M450600ZS / RM690B0，450×600 RGB888，QSPI 4-lane IM[1:0]=10，51P FPC 粘接，不使用转接板）。
- 背面：
  1. **51P FPC 座**：屏幕 + 触摸排线。
  2. **BV6820A**：AMOLED 电源管理（ELVDD/ELVSS/AVDD）；ENA←GPIO55（上板 100k 下拉默认关断）；SWIRE 面板 pin12 ↔ BV6820A A4（1M 下拉）；L1 2.2µH、10µF×4；PVIN=+3V3_DISP（3.2–5.0V，满载≥3.2V）。
  3. **GTW623 触摸**：IIC1_SCL=GPIO6、IIC1_SDA=GPIO7（上板 4.7k 上拉到 TP_VDDIO）；TOUCH_INT=GPIO5（10k 上拉）；TOUCH_RST=GPIO56（3.3k 下拉，GTW623 pin47）；TP_AVDD/TP_VDDIO=+3V3_DISP。
  4. **SD 卡座**：microSD，SDIO D0–D3=GPIO20–23、CLK=GPIO24、CMD=GPIO25（BTB-L A6–A11）；SD_CD=GPIO57（BTB-T B14，10k 上拉）；+3V3_SD（BTB-L B14/A15）；卡座旁 10µF+0.1µF；SDIO 复位默认 VDDPST_SD=3.3V。
  5. **ES8389 音频**：I2S1_MCLK=GPIO15（pin4）、BCLK=GPIO16（pin8）、LRCK=GPIO17（pin10）、DOUT=GPIO18（pin9 DSDIN）、DIN=GPIO19←ASDOUT（pin11）；IIC2 地址 0x10：SCL=GPIO3（pin3 CCLK）、SDA=GPIO4（pin2 CDATA）；AVDD pin17←+3V3_DAC（上板 TPS7A2033）；DVDD/PVDD pin5/6←+3V3_AUD；3.5mm 耳机座由内置耳放驱动；模拟麦 MIC1P/N 接 ES8389。
  6. **上板电源管理**：
     - +3V3_DISP：限流/eFuse 600–800mA（BTB-T A15/B15/A16）→ BV6820A PVIN、面板 VCI/VDDIO、TP_AVDD/TP_VDDIO；全亮 typ 72.2mA@800nits。
     - +3V3_AUD：限流 300–500mA（BTB-L A13/B13）→ ES8389 DVDD/PVDD。
     - VSYS_SW（BTB-L A14）→ TPS7A2033 LDO → +3V3_DAC → ES8389 AVDD pin17。
     - +3V3_SD：限流/开关 300mA（BTB-L B14/A15）→ SD 卡座；写峰值 200mA 预留。
     - 各支路滤波/去耦集中在上板背面。

## 4. 下板内容（MCU / 接口 / 电源板）

- 正面：WT0132S31-S1（模组居中靠上，顺时针旋转90°）、BTB-T（上边）、BTB-L（左边）、USB-C（底部，FUSB + HUSB）、SH1.0-10P（右侧靠上）、按钮/编码器（靠边）、IPEX 天线座（靠近模组右边靠上 ANT 引脚）。
- 背面：
  - **TCA9555**：IIC2（GPIO3/4），地址 0x20，INT→GPIO40（10k 上拉）。使用：P00=BACK_BTN、P11=BTN1、P12=BTN2、P15=ENC_S、P10=STAT_LED、P07=USB_VBUS_DET、P06=PMIC_IRQ（可选）；其余 P01–P05、P13、P14、P16、P17 空闲。
  - **QMI8658A**：IIC2（SCL=GPIO3、SDA=GPIO4），地址 0x6A（SA0/SDO 高/悬空，内部上拉）或 0x6B（SA0 拉低）；CS 接高选 I²C/I³C 模式，SDx/SCx 接 VDDIO 或 GND；VDD/VDDIO 1.71–3.6V 用 +3V3_SYS，0.1µF+1µF 去耦；INT1/INT2 不使用（NC/测试点）；与 TCA 共用下板 IIC2 分支，4.7k 上拉一组放下板主端。
  - **电源**：BQ24075 电池管理/充电；TPS63802 3.3V 升降压（+3V3_SYS，供 S31/TCA/QMI8658A/USB 等）；SW_PWR/Q1 硬件开关机；电池座；GPIO42 电池 ADC 分压。DC-DC 开关节点/电感远离 QMI8658A 与晶振。
  - 阻容/去耦/测试点；上板电源管理芯片 TPS7A2033 不在下板。

## 5. 接口约定

### 5.1 IIC

- **IIC1（触摸专用）**：GPIO6/7 + TOUCH_INT GPIO5；仅 GTW623；上板 4.7k 上拉到 TP_VDDIO。
- **IIC2（其他）**：GPIO3/4；下板 TCA9555 0x20 + QMI8658A 0x6A/0x6B；上板 ES8389 0x10；4.7k 上拉一组放下板主端。

### 5.2 SH1.0-10P（下板正面右侧靠上）

1=+5V，2=+5V，3=GND，4=I2S0_MCLK=GPIO43，5=I2S0_BCLK=GPIO44，6=GND，7=I2S0_WS=GPIO45，8=I2S0_DIN=GPIO46，9=UART1_TX=GPIO47，10=UART1_RX=GPIO48（信号 3.3V 电平，外设 IO 必须兼容 3.3V；全部下板本地，不跨 BTB；+5V 来源/限流待确认）。

### 5.3 USB

- **FUSB**：GPIO33=USB1P1_DN→D−（模组 pin35），GPIO34=USB1P1_DP→D+（模组 pin36）；USB Serial/JTAG 烧录/日志。
- **HUSB**：模组 pin33=USB_DP(D+)，pin34=USB_DM(D−)；USB 2.0 High-Speed OTG（UAC2+CDC+HID）。

## 6. QSPI / LVGL / RGB888 与内部 RAM

- 屏幕为 2.4" AMOLED 450×600 RGB888（RM690B0 / AM240M450600ZS）；S31 无 MIPI DSI，采用 QSPI 4-lane（IM[1:0]=10，IM1=+3.3V/IM0=GND），**固定 SPI2 IO_MUX GPIO9–14**；面板 QSPI 线序：GPIO11(D/DQ0)→面板pin18(SDI/RDX)、GPIO13(Q/DQ1)→pin19(DCX)、GPIO14(WP/DQ2)→pin23(D0)、GPIO9(HOLD/DQ3)→pin24(D1)；GPIO10=CSX→pin21、GPIO12=SCLK→pin20；面板 pin25/pin26 NC；RESX=GPIO8→pin15；TE=GPIO35→pin13；AMOLED_EN=GPIO55；TOUCH_RST=GPIO56。
- 全屏 450×600×3 = **810,000 B/帧**；80MHz 理论最短约 **20.25ms**（≈49fps），全屏 60Hz 不可达；使用 LVGL 局部刷新 + 面板 GRAM，无需全屏扫描缓冲。
- 内部 SRAM 双条带 2×450×8×3 = 21,600 B + 驱动/状态约 12KiB ≈ **33,888 B**；LVGL heap 4MiB、任务栈 16KiB 放 PSRAM；可选全屏截图缓冲 810,000B 放 PSRAM；UI 任务固定 CPU0 低优先级。
- 保留内部连续 arena 给音频编码；播放期间 `sram_largest` 保持 >64KiB（LHDC 默认关闭）。
- 亮度由 RM690B0 命令 `0x51` 控制，无背光 PWM/升压。

## 7. 上电时序与设计检查

1. 上电/复位：TCA/QMI8658A/ES8389 等外设保持默认；`AMOLED_EN=GPIO55` 由 100k 下拉默认关断；`TOUCH_RST=GPIO56` 由 3.3k 下拉保持复位。
2. 上板限流/eFuse 与 TPS7A2033 稳定 → `PVIN` 实测≥3.2V。
3. 释放 `AMOLED_EN` → BV6820A 产生 ELVDD/ELVSS → 释放 `LCD_RESX` → QSPI 初始化 → 释放 `TOUCH_RST`。
4. 首板重点验证：
   - QSPI 80MHz（GPIO9–14 SPI2 IO_MUX）SI/眼图与时序。
   - GPIO3–7（LP 域）作为 HP IIC1/IIC2 的波形与上拉。
   - ES8389 地址 0x10、GTW623 地址与中断、SD_CD、TCA9555 0x20、QMI8658A 0x6A/0x6B（IIC2）。
   - SDIO 3.3V/1.8V 配置一致（VDDPST_SD 默认 3.3V）。
   - GPIO55/56/57 原 pad JTAG：保持 GPIO37 高/默认 eFuse USB Serial/JTAG；验证复位期间 AMOLED_EN/TOUCH_RST/SD_CD 电平。
   - GPIO58–61 暂不使用，保持悬空/测试点；GPIO60/61 strap 默认弱上拉高，GPIO61 下载时保证 GPIO60=1。
   - BTB 电源压降/回流、+3V3_DISP 满亮 PVIN≥3.2V、+3V3_SD 写峰值压降。
   - IPEX 外置天线 RF 性能与净空；BTB 机械固定、外壳+螺丝承力，BTB 不承受 SD/耳机插拔力。
   - GPIO42 ADC 分压校准（≤2.1V 量程）。

## 8. 文档索引

- 完整引脚/连接/复位/上下拉：`pinout.xlsx`
- 屏幕/触摸/ES8389/BV6820A/TCA9555 网络表与 BOM：`screen-subsystem-schematic.md`
- 需求与路由：`product-plan.md`
- 移植进度：`porting-status.md`、`porting-notes.md`
