# 新产品需求与路由规划

## 定位

ESP32-S31 多功能音频播放/路由设备：支持本地 SD 卡、外部 I2S 和 USB 音频输入，
支持蓝牙 A2DP 和有线（ES8389 内置耳放/耳机座，或开发板外接 I2S DAC）输出。

## 源 × 输出矩阵

| 输入源 | 蓝牙 A2DP 输出 | 有线 I2S 输出 |
|---|---|---|
| SD 卡本地播放 | 已实现（固件路由） | 已实现（固件路由） |
| 外部 I2S 输入 | 已实现（固件路由） | 已实现（固件路由） |
| USB 音频输入（UAC2） | 已实现（固件路由） | 已实现（固件路由） |

已确定的输出/输入约束：

- 有线输出（最终双板：I2S1 → ES8389 内置耳放 → 3.5mm 耳机座；当前开发板测试用外部 I2S DAC/耳放）：最高支持 192k/24-bit（DAC/耳放需支持对应采样率）
- 蓝牙输出（A2DP Source）：最高 96k/24-bit（LDAC/LHDC）；SBC/AAC/AAC-ELD 为 48k/16-bit 路径，蓝牙不超过 96k（LHDC V5 编码器可通过 `CONFIG_USBPODS_ENABLE_LHDC` 关闭，默认不编译以节省内部 RAM）
- 外部 I2S 输入（I2S0 RX）：通过 UART1 与外部源设备通信协调采样率/格式，最高 192k/24-bit
- SD 卡本地文件：源采样率不可改，只能向下采样（downsample）以适配输出/编码上限；不向上采样
- 本地格式支持范围：AAC（ADTS `.aac` 与 MP4/M4A `.m4a` 的 AAC 音轨；ALAC 不支持）、WAV、MP3（最高 48k）、FLAC（可到 24-bit/192k，192k 仅走有线输出）
- 当前固件已实现：`media_decoder`（dr_libs WAV/FLAC/MP3 + FDK-AAC ADTS/M4A raw）与 `media_player`；独占输入（UAC2 / I2S+UART / SD）与独占输出（蓝牙 / 有线 I2S）通过路由层选择；有线按目标只降不升、蓝牙仅允许 44.1k→48k 例外升采样；外部 I2S0 输入通过 UART1 协议 `SET I2S RATE <hz> BITS <16|24> ROLE <master|slave>` 协商格式

## 硬件规划参考（2026-12-22 定稿）

- **最终方案唯一准绳**：完整逐脚引脚、BTB 脚位、上下板连接、芯片方位、GPIO 复用/复位/上下拉、接口表见
  [pinout.xlsx](pinout.xlsx)。
- 方案总览：[companion-board-plan.md](companion-board-plan.md)；
  屏幕/触摸/BV6820A/ES8389/TCA9555 网络表与 BOM：[screen-subsystem-schematic.md](screen-subsystem-schematic.md)。
- **结构**：上下两块 PCB（约 38×51 mm）正面对贴，两颗 **36P（2×18）0.4 mm BTB**：**BTB-T 在上边、BTB-L 在左边**；WT0132S31-S1 模组在下板正面居中靠上并**顺时针旋转 90°**。
- **BTB-T 上边 36P**：高速 10 根（IIC2 GPIO3/4、IIC1 GPIO6/7、QSPI6 GPIO9–14，每根信号 B 排正对 GND）+ 列 11 整列 GND 隔离 + 慢速 6 根（SW_WAKE GPIO2、TOUCH_INT GPIO5、LCD_RESX GPIO8、AMOLED_EN GPIO55、TOUCH_RST GPIO56、SD_CD GPIO57）+ +3V3_DISP×3 + GND×17。
- **BTB-L 左边 36P**：I2S1 GPIO15–19、SDIO GPIO20–25、LCD_TE GPIO35（每根信号 B 排正对 GND）+ +3V3_AUD×2、VSYS_SW、+3V3_SD×2 + GND×19。
- **模组电源脚**：pin28=GND、pin29/30=3V3、pin31=GND，不收入 BTB，直接接电源/地铜皮。
- **上板内容**：2.4" AMOLED（正面粘接）；背面 51P FPC、BV6820A、GTW623 触摸、microSD 卡座、ES8389 + 3.5mm 耳机座 + 模拟麦、上板电源管理（限流/eFuse + TPS7A2033 + 去耦）；**无上板 IO 扩展芯片**。
- **下板内容**：S31、BTB-T/BTB-L、FUSB/HUSB USB-C、SH1.0-10P（外部 I2S0+UART1，下板正面右侧靠上）、按钮/编码器、IPEX 天线、TCA9555 0x20、QMI8658A 0x6A/0x6B（无 INT）、BQ24075、TPS63802、电池座、SW_PWR/Q1。
- **引脚分配要点**（完整表见 xlsx）：
  - **QSPI AMOLED**：450×600 RGB888（RM690B0 / AM240M450600ZS，IM[1:0]=10），**SPI2 固定 IO_MUX GPIO9–14**；面板 QSPI 线序：GPIO11(D/DQ0)→pin18(SDI/RDX)、GPIO13(Q/DQ1)→pin19(DCX)、GPIO14(WP/DQ2)→pin23(D0)、GPIO9(HOLD/DQ3)→pin24(D1)；GPIO10=CSX→pin21、GPIO12=SCLK→pin20；pin25/26 NC；80MHz 目标；RESX=GPIO8；TE=GPIO35；AMOLED_EN=GPIO55；无背光 PWM，亮度用 RM690B0 0x51；51P FPC 直连上板 FPC 座。
  - **触摸 GTW623**：IIC1 触摸专用（SCL=GPIO6、SDA=GPIO7、INT=GPIO5）；TOUCH_RST=GPIO56（GTW623 pin47）；4.7k 上拉 TP_VDDIO；ESD 靠近 FPC。
  - **IIC 总线**：IIC1=触摸 GPIO6/7+INT5；IIC2=其他 GPIO3/4（下板 TCA9555 0x20 + QMI8658A 0x6A/0x6B，上板 ES8389 0x10；4.7k 上拉一组放下板主端）。
  - **TCA9555（下板）**：16-bit I/O 扩展，地址 0x20，INT→GPIO40（下板本地）；已用 P00=BACK_BTN、P11=BTN1、P12=BTN2、P15=ENC_S、P10=STAT_LED、P07=USB_VBUS_DET、P06=PMIC_IRQ（可选）；其余空闲；触摸复位不在 TCA。
  - **QMI8658A**：下板背面，IIC2 0x6A/0x6B（SA0 strap；CS 高选 I2C，SDx/SCx 接 VDDIO/GND；VDD/VDDIO 3.3V），不使用 INT。
  - **编码器**：A/B 直连 GPIO38/39（PCNT）；S 按键接 TCA9555 P15。
  - **ES8389 音频**：I2S1 5 根（MCLK=GPIO15、BCLK=GPIO16、LRCK=GPIO17、DOUT=GPIO18、DIN=GPIO19，全部经 BTB-L A1–A5）；IIC2 地址 0x10；AVDD=+3V3_DAC（上板 TPS7A2033 由 VSYS_SW 生成）；DVDD/PVDD=+3V3_AUD；3.5mm 耳机座由内置耳放驱动；模拟麦 MIC1P/N 接 ES8389。
  - **SD 卡**：上板 SDIO 4-bit D0–D3=GPIO20–23、CLK=GPIO24、CMD=GPIO25（BTB-L A6–A11）；SD_CD=GPIO57（BTB-T B14）；+3V3_SD（BTB-L B14/A15）；卡座 3.3V 供电，VDDPST_SD 默认 3.3V。
  - **外部 I2S0 + UART1**：SH1.0-10P（下板正面右侧靠上），1=+5V、2=+5V、3=GND、4=I2S0_MCLK GPIO43、5=BCLK GPIO44、6=GND、7=WS GPIO45、8=DIN GPIO46、9=UART1_TX GPIO47、10=UART1_RX GPIO48；信号 3.3V，外设 IO 必须兼容 3.3V；下板本地不跨 BTB；+5V 来源/限流待确认。
  - **FUSB**：GPIO33=USB1P1_DN→D−（模组 pin35）、GPIO34=USB1P1_DP→D+（模组 pin36）→ USB-C（USB Serial/JTAG 烧录/日志/控制台）；不再使用 UART0+CH343P。
  - **HUSB**：模组 pin33=USB_DP(D+)、pin34=USB_DM(D−) → USB-C（UAC2+CDC+HID+OTA / ROM USB-OTG）；不占 GPIO。
  - **其他**：GPIO0/1=32.768kHz 晶振；GPIO2=SW_WAKE（唤醒键，BTB-T A12）；GPIO36/37=strap（GPIO37 10k 上拉保持高选 USB Serial/JTAG，GPIO36 VDD_SPI 保持高）；GPIO42=BAT_ADC（ADC1_CH0_N，100k/100k+0.1µF）；GPIO60/61=boot/download strap；GPIO49–54 空闲（49–53 clean HP；54 pad JTAG MTDO）；**GPIO58–61 暂不使用**（不接 BTB）。
  - **GPIO55/56/57**：原 pad JTAG MTCK/MTDI/MTMS；默认 JTAG 源=USB Serial/JTAG，pad JTAG 未启用；保持 GPIO37 高；复位默认无内部上下拉，由外部 100k/3.3k/10k 电阻决定。
  - **统计**：62 GPIO = 42 已分配（跨板 BTB 28 + 下板本地 14）+ 12 空闲 + 8 保留/NC；模组 64 脚 = 54 GPIO + 10 专用脚。
  - **电源**：下板 BQ24075 + TPS63802；上板 +3V3_DISP 600–800mA、+3V3_AUD 300–500mA、+3V3_SD 300mA 限流，TPS7A2033 产生 +3V3_DAC。
  - **射频**：模组 pin63=ANT，顺时针旋转后位于模组右边靠上，IPEX 外置天线，50Ω 匹配。
- **开发板与测试固件**：当前 WT9932S31-TINY 测试固件仍使用测试引脚（I2S0 49/50/51、I2S1 43/44/45+MCLK35、UART1 52/53、三路 I2C 等），正式双板打样后按 `pinout.xlsx` 与上表切换；详见 README 与 `sdkconfig.defaults.esp32s31` 注释。

## 从 USBPods 迁入的显示/LVGL 规划要点

以下内容原位于 USBPods 的 review/roadmap 文档，属于本新产品文档范围：

- 屏幕为 Osptek AM240M450600ZS 2.4" AMOLED（450×600，RGB888，RM690B0）；S31 无 MIPI DSI，
  采用 QSPI 4-lane（IM[1:0]=10），80 MHz SPI2 固定 IO_MUX GPIO9–14；直接 51-pin FPC 到上板
  FPC 座，不使用转接板；上下两块 PCB 经两颗 36P（2×18）0.4mm BTB 连接（BTB-T 上边/BTB-L 左边）。
- 刷新/显存方案：QSPI 全屏 810,000 B/帧，80 MHz 理论最短 20.25 ms（约 49 fps），全屏 60 Hz
  不可达；使用 LVGL 局部刷新（partial refresh），面板内部 GRAM 保存画面，无需 PSRAM 全屏扫描缓冲。
  内部 SRAM 双条带 2×450×8×3 = 21,600 B + 驱动/状态预留约 12 KiB = 33,888 B；LVGL heap 4 MiB、
  任务栈 16 KiB 放 PSRAM，可选全屏截图缓冲 810,000 B 放 PSRAM；UI 任务固定 CPU0 低优先级。
- QSPI 驱动需处理 RM690B0 的 0x02/0x32 四字节帧头（`idoc/esp_lcd_rm690b0` 或自定义 panel IO）；
  屏厂 PDF 只有 MIPI 初始化序列，需另取 QSPI 初始化序列。
- 内部保留块不得挤占音频编码的连续 arena（播放期间 `sram_largest` 保持 >64 KiB，LHDC 默认关闭）。
- 具体缓冲/预算与 screen review 见 `companion-board-plan.md` 第 6 节及
  `screen-subsystem-schematic.md` 第 11 节。

## 迁移来源与边界

- 迁移自 `Rh-i/usbpods_s31` v1.0.9（USB UAC2 声卡 → 蓝牙 A2DP）。
- 原 USBPods 工程只保留 USB 声卡功能；本目录承接新的 SD/I2S/USB 播放与
  I2S/耳放/蓝牙输出产品规划。
- 当前已在 `media_player_s31` 建立固件工程（移植自 USBPods v1.0.9，已同步 v1.0.10 共享队列调整）；当前实现进度和开发板验证见 `porting-status.md`。
