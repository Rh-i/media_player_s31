# ESP32-S31 主控板硬件方案（定稿）

完整引脚表/模组64P/芯片方位图/接口表见 [pinout.xlsx](pinout.xlsx)。

## 主控板概览

- 主控：WT0132S31-S1（ESP32-S31，64-pin）；原理图未标出的引脚不分配功能（NC/保留）。
- 显示：2.4" AMOLED 450×600 RGB888，**RM690B0 QSPI 4-lane**（无 I2C 地址，使用 QSPI + 控制 GPIO）。
- 触摸：与 ES8389、RDA5807M 共用 UPIIC。
- 音频：ES8389 + 模拟麦克风（I2S1）。
- 存储：microSD（SDIO + SD_CD）。
- 时间/姿态：外部 RTC + QMI8658A（RTCIIC）。
- 外部接口：SH1.0-10P（I2S0+UART1，2×+5V 输入、2×GND）。
- USB：USB1 FS=FUSB USB Serial/JTAG；USB2 HS=HUSB 复合设备（UAC2+CDC+HID+USB MSC，SD 卡映射为 U 盘）；DFU/OTA 与手柄 Host 方案见 [usb-plan.md](usb-plan.md)。
- USB 手柄方案（后续目标，当前不实现）：独立掌机/模拟器规划采用 **HUSB HS OTG Host + 外部 5V/CC 改板**；
  当前功能板未设计 USB-C CC DFP/DRP 与 5V VBUS 输出电路，因此本阶段不做 Host 端口，HUSB 保持
  Device 复合设备。后续改板需加入独立 5V VBUS 升压/开关/限流和 CC Host 角色，游戏模式下不接电脑、
  不提供 UAC2/CDC/MSC/HID，FUSB 保留烧录/JTAG。
- 电源/按键：BQ24075RGTR、WAKEPIN、拨轮编码器、WS2812。

## 引脚分配摘要

| 功能 | S31 引脚 |
|---|---|
| 唤醒键 WAKEPIN | GPIO0 |
| SD_CD | GPIO1 |
| 触摸复位/中断 | TOUCH_RST=GPIO2，TOUCH_INT=GPIO5 |
| 显示控制 | AMOLED_EN=GPIO3，LCD_TE=GPIO4，LCD_RESX=GPIO8 |
| QSPI | D3=GPIO9，CSX=GPIO10，D0=GPIO11，SCLK=GPIO12，D1=GPIO13，D2=GPIO14 |
| UPIIC | SCL=GPIO6，SDA=GPIO7（ES8389+RDA5807M+触摸） |
| I2S1（ES8389+模拟麦） | MCLK=GPIO15，BCLK=GPIO16，LRCK=GPIO17，DOUT=GPIO18，DIN=GPIO19 |
| microSD | D0–D3=GPIO20–23，CLK=GPIO24，CMD=GPIO25 |
| USB1 FS/FUSB | USB1_DM=GPIO33，USB1_DP=GPIO34（模组 pin35/36） |
| USB2 HS/HUSB | 模组 pin33=USBDP(D+)，pin34=USBDM(D−) |
| BQ24075RGTR | BAT_ADC=GPIO42，CHG=GPIO44，PGD=GPIO45 |
| WS2812 | LEDD=GPIO43 |
| RTCIIC | SDA=GPIO47，SCL=GPIO48，4.7k 上拉 3V3；RTC+QMI8658A |
| I2S0（SH1.0-10P） | DIN=GPIO49，WS=GPIO50，BCLK=GPIO51，MCLK=GPIO52 |
| UART1（SH1.0-10P） | TX=GPIO53，RX=GPIO54 |
| 拨轮编码器 | ENCB=GPIO55，ENCS=GPIO56，ENCA=GPIO57 |
| Strap/专用 | GPIO36/37 10k 上拉 3V3；GPIO60 R25 10k 上拉 3V3；GPIO61 BOOT；EN=pin1（单独按钮/上拉） |
| 未用/保留 | GPIO35/38/39/40/46/58/59 NC；GPIO26–32/41 保留；pin63 ANT 净空 |

- 模组电源：pin29/30=3V3（并联），pin28/31=GND；C25=100nF/1uF/10uF；pin32 IO35 NC。
- GPIO 统计：62 GPIO = **43 已分配 + 11 空闲/strap/NC + 8 保留/NC**。

## QSPI 面板线序（RM690B0）

- 控制器：**RM690B0**，QSPI 4-lane，450×600 RGB888；无 I2C 地址，使用 QSPI + 控制 GPIO（RESX/CSX/SCLK/D0–D3/TE/AMOLED_EN）。
- 面板端 QSPI 数据脚：**GPIO11(DQ0)→pin18(SDI/RDX)、GPIO13(DQ1)→pin19(DCX)、GPIO14(DQ2)→pin23(D0)、GPIO9(DQ3)→pin24(D1)**；pin25/26 NC。
- CSX=GPIO10→pin21；SCLK=GPIO12→pin20；RESX=GPIO8→pin15；TE=GPIO4→pin13；AMOLED_EN=GPIO3；TOUCH_RST=GPIO2；TOUCH_INT=GPIO5。
- 亮度：RM690B0 命令 `0x51`，无背光 PWM；IM1=+3.3V/IM0=GND；51P FPC。
- LVGL：全屏 810,000 B/帧，80MHz 理论约 20.25ms/帧；局部刷新+面板 GRAM；内部 SRAM 双条带 21,600 B + 驱动/状态约 12KiB ≈33,888 B；LVGL heap/任务栈可放 PSRAM。

## 接口要点

### UPIIC / RTCIIC 器件地址（7-bit）
- **UPIIC（GPIO6/7）**：ES8389 + RDA5807M + 屏幕触摸。

| 总线 | 器件 | 7-bit 地址 | 说明 |
|---|---|---:|---|
| UPIIC | ES8389 | **0x13** | 7-bit 地址格式 `00100xy`，`xy=AD1+AD0`；本板 AD1=1、AD0=1 → `0010011b`（8-bit 写地址 0x26） |
| UPIIC | RDA5807M | **0x10** | `0010000b`（8-bit 写地址 0x20） |
| UPIIC | 触摸屏 | **0x2C** | 7-bit，与 ES8389/RDA5807M 共用 UPIIC |
| RTCIIC | 外部 RTC | **0x51** | 7-bit；R21/R30 4.7k 上拉到 3V3 |
| RTCIIC | QMI8658A | **0x6A** | 原理图 ISA0=1；若 bring-up 无 ACK，核对 SA0/ISA0 电平与手册 0x6A/0x6B 映射 |

- **RTCIIC（GPIO48/47）**：R21/R30 4.7k 上拉到 3V3；RTC=0x51，QMI8658A=0x6A（ISA0=1），QMI INT 未用。
- **I2S1**：GPIO15–19 → ES8389 + 模拟麦；ES8389 控制走 UPIIC（地址 0x13）。
- **代码侧器件表**：`user/src/bsp/board_devices.h`（含屏幕控制器描述），控制台 `i2c dev` / `i2c scan` 可查看/探测。

### SH1.0-10P（I2S0+UART1）
| 脚 | 信号 | GPIO |
|---:|---|---|
| 1/2 | +5V 输入 | — |
| 3/6 | GND | — |
| 4 | I2S0_MCLK | GPIO52 |
| 5 | I2S0_BCLK | GPIO51 |
| 7 | I2S0_WS | GPIO50 |
| 8 | I2S0_DIN | GPIO49 |
| 9 | UART1_TX | GPIO53 |
| 10 | UART1_RX | GPIO54 |

信号 3.3V；外部设备向 S31 发送 I2S，UART1 用于配对蓝牙/传输信息；2×+5V 为外部输入。

### 按键 / 指示 / Strap / 电源
- **WAKEPIN=GPIO0**：长按硬件自动开关机；短按给 S31 消息进入熄屏模式。
- **编码器**：ENCB=GPIO55、ENCS=GPIO56、ENCA=GPIO57（拨轮开关/旋钮编码器 A/B/S）。
- **LEDD=GPIO43**：WS2812 数据。
- **BQ24075RGTR**：PGD=GPIO45、CHG=GPIO44、BAT_ADC=GPIO42（电池电压测量）。
- **Strap**：GPIO36/37 10k 上拉 3V3；GPIO37 选 USB Serial/JTAG、释放 pad JTAG；GPIO60 10k 上拉 3V3；GPIO61 BOOT（单独按钮/上拉）；EN=pin1（单独按钮/上拉）。
- **ANT**：模组 pin63，官方外置天线画法此处净空。

## 检查清单

- [ ] QSPI 面板 pin18/19/23/24 对应 GPIO11/13/14/9；pin25/26 NC。
- [ ] UPIIC（GPIO6/7）与 RTCIIC（GPIO48/47）上拉、器件地址确认。
- [ ] I2S1 GPIO15–19 到 ES8389+模拟麦；SDIO GPIO20–25 + SD_CD GPIO1。
- [ ] SH1.0-10P 2×+5V 输入/2×GND；I2S0/UART1 信号 3.3V。
- [ ] USB1 GPIO33/34 FUSB；USB2 模组 pin33/34 HUSB。
- [ ] GPIO36/37/60 上拉、GPIO61 BOOT、EN、WAKEPIN、编码器、WS2812、BQ24075 引脚与原理图核对。
- [ ] GPIO63 ANT 净空；NC/保留脚未误用。
