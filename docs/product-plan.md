# 新产品需求与路由规划（文档阶段）

## 定位

ESP32-S31 多功能音频播放/路由设备：支持本地 SD 卡、外部 I2S 和 USB 音频输入，
支持蓝牙 A2DP 和 I2S/其他耳放有线输出。

## 源 × 输出矩阵

| 输入源 | 蓝牙 A2DP 输出 | I2S / 其他耳放有线输出 |
|---|---|---|
| SD 卡本地播放 | 待实现 | 待实现 |
| 外部 I2S 输入 | 待实现 | 待实现 |
| USB 音频输入 | 待实现 | 待实现 |

已确定的输出/输入约束：

- 有线输出（I2S1 从机 ↔ CS43131）：最高支持 192k/24-bit（DAC/耳放需支持对应采样率）
- 蓝牙输出（A2DP Source）：最高 96k/24-bit（LDAC/LHDC）；SBC/AAC/AAC-ELD 为 48k/16-bit 路径，蓝牙不超过 96k（LHDC V5 编码器可通过 `CONFIG_USBPODS_ENABLE_LHDC` 关闭，默认不编译以节省内部 RAM）
- 外部 I2S 输入（I2S0 RX）：通过 UART1 与外部源设备通信协调采样率/格式，最高 192k/24-bit
- SD 卡本地文件：源采样率不可改，只能向下采样（downsample）以适配输出/编码上限；不向上采样
- 本地格式支持范围：AAC（ADTS `.aac` 与 MP4/M4A `.m4a` 的 AAC 音轨；ALAC 不支持）、WAV、MP3（最高 48k）、FLAC（可到 24-bit/192k，192k 仅走有线输出）
- 当前固件已实现：`media_decoder`（dr_libs WAV/FLAC/MP3 + FDK-AAC ADTS/M4A raw）与 `media_player`；独占输入（UAC2 / I2S+UART / SD）与独占输出（蓝牙 / 有线 I2S）通过路由层选择；有线按目标只降不升、蓝牙仅允许 44.1k→48k 例外升采样；外部 I2S0 输入通过 UART1 协议 `SET I2S RATE <hz> BITS <16|24> ROLE <master|slave>` 协商格式

## 硬件规划参考

- 副机总方案（引脚、供电、内部 RAM）：见 `companion-board-plan.md`。
- 屏幕/触摸/BV6820A/TCA9555 原理图网络表与 BOM：见 `screen-subsystem-schematic.md`。
- 可交互引脚图：见 `pinout.html`。
- 已规划的硬件接口包括：
  - SDIO slot0：GPIO20–25（SD 卡，D0=20/D1=21/D2=22/D3=23/CLK=24/CMD=25）
  - QSPI AMOLED：AM240M450600ZS（RM690B0，450×600 RGB888，IM[1:0]=10），SPI2_HOST GPIO matrix（目标 80 MHz）：CSX=GPIO8、SCLK=GPIO9、D0–D3=GPIO10–13；RESX=GPIO14、TE=GPIO15、AMOLED_EN=GPIO19（BV6820A ENA）；无背光 PWM
  - 触摸：GTW623，**专用 I2C0** SCL=GPIO16/SDA=GPIO17/INT=GPIO18（紧邻 QSPI 屏幕引脚，PCB 靠近 QSPI FPC）、RST=TCA9555 P04（默认 3.3V + 预留 1.8V 电平转换 footprint，自行兼容处理）
  - 低速 IO：TCA9555 16-bit（**专用 I2C1** GPIO46/47 + INT GPIO48，地址 0x20），P00–P07/P10–P17 全部用满：P00–P03 状态、P04 触摸 RST、P05–P07 SD_CD/PMIC_IRQ/USB_VBUS_DET、P10 LED、P11–P12 BTN1/2、P13–P14 CS43131 RST/INT、P15–P17 BQ24075 CE/EN1/EN2
  - IMU / DAC：MPU6050 + CS43131 **共用 LP_I2C0**（`LP_I2C_NUM_0`，RTCIO）SCL=GPIO2/SDA=GPIO3/MPU INT=GPIO4（100k 起/最高 400k，FIFO 16B）；CS43131 默认 MCU I2C 配置（地址 0x30–0x33，RST/INT=TCA P13/P14），MPU 0x68/0x69 不冲突
  - 结构：尽量单板集成、不跨板；QSPI 屏幕直接 51-pin FPC 到主板 FPC 座，不使用任何转接板
  - 编码器：A/B/S 直连 MCU GPIO38/39/40（PCNT + 按键），不再经过 IO 扩展器
  - I2S0：GPIO49/50/51（外部音频输入，最高 192k/24）
  - I2S1：Rev B 正式 GPIO54/55/56（I2S1 从机：BCLK/WS 来自 CS43131，DOUT → CS43131；与 TCA9555/I2S0/UART1 形成连续 GPIO46–57）；当前无屏测试固件临时使用 GPIO43/44/45 + MCLK=GPIO35（均 <47，便于杜邦线接 CS4344）
  - UART1：GPIO52/53（外部设备通信，可用于耳放控制等）
  - FUSB：USB1P1_DN/DP（64-pin 符号 35/36，引脚表 GPIO33/34 焊盘）→ FUSB USB-C（USB Serial/JTAG 烧录/日志/控制台）；不再使用 UART0 + CH343P，GPIO58/59 释放为空闲/测试点
  - HUSB：模块专用 USB_DP/DM（pin40/41）→ HUSB USB-C（UAC2+CDC+HID+OTA / ROM USB-OTG）；GPIO37 10k 上拉保持高以选 FUSB 并释放 GPIO54–57
  - RTC：GPIO0/1；电池 ADC：GPIO42；备用 GPIO57 预留 AMOLED SWIRE 0Ω/DNP

## 从 USBPods 迁入的显示/LVGL 规划要点

以下内容原位于 USBPods 的 review/roadmap 文档，属于本新产品文档范围：

- 屏幕为 Osptek AM240M450600ZS 2.4" AMOLED（450×600，RGB888，RM690B0）；S31 无 MIPI DSI，
  采用 QSPI 4-lane（IM[1:0]=10），80 MHz GPIO matrix；直接 51-pin FPC 到主板 FPC 座，
  **不使用转接板**；单板设计、尽量不跨板。
- 刷新/显存方案：QSPI 全屏 810,000 B/帧，80 MHz 理论最短 20.25 ms（约 49 fps），全屏 60 Hz
  不可达；使用 LVGL 局部刷新（partial refresh），面板内部 GRAM 保存画面，无需 PSRAM 全屏扫描缓冲。
  内部 SRAM 双条带 2×450×8×3 = 21,600 B + 驱动/状态预留约 12 KiB = 33,888 B；LVGL heap 4 MiB、
  任务栈 16 KiB 放 PSRAM，可选全屏截图缓冲 810,000 B 放 PSRAM；UI 任务固定 CPU0 低优先级。
- QSPI 驱动需处理 RM690B0 的 0x02/0x32 四字节帧头（`idoc/esp_lcd_rm690b0` 或自定义 panel IO）；
  屏厂 PDF 只有 MIPI 初始化序列，需另取 QSPI 初始化序列。
- 内部保留块不得挤占音频编码的连续 arena（播放期间 `sram_largest` 保持 >64 KiB，LHDC 默认关闭）。
- 具体缓冲/预算与 screen review 见 `companion-board-plan.md` 第 7 节及
  `screen-subsystem-schematic.md` 第 7–8、12 节。

## 迁移来源与边界

- 迁移自 `Rh-i/usbpods_s31` v1.0.9（USB UAC2 声卡 → 蓝牙 A2DP）。
- 原 USBPods 工程只保留 USB 声卡功能；本目录承接新的 SD/I2S/USB 播放与
  I2S/耳放/蓝牙输出产品规划。
- 当前已在 `media_player_s31` 建立固件工程（移植自 USBPods v1.0.9，已同步 v1.0.10 共享队列调整）；当前实现进度和开发板验证见 `porting-status.md`。
