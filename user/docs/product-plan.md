# 新产品需求与路由规划

## 定位

ESP32-S31 音频播放/路由设备：支持 SD 卡、外部 I2S、USB UAC2 输入；支持蓝牙 A2DP 与有线 I2S1（ES8389）输出。

## 源 × 输出矩阵

| 输入源 | 蓝牙 A2DP | 有线 I2S1 |
|---|---|---|
| SD 卡本地播放 | 已实现 | 已实现 |
| 外部 I2S0 输入 | 已实现 | 已实现 |
| USB UAC2 输入 | 已实现 | 已实现 |

## 约束

- 有线输出：ES8389 内置耳放/耳机座（I2S1 GPIO15–19），最高 192k/24-bit。
- 蓝牙输出：最高 96k/24（LDAC；LHDC 可选编译，默认关闭）；SBC/AAC/AAC-ELD 48k/16。
- 采样率只降不升；唯一例外蓝牙 44.1k→48k；位深支持 24→16、16→24 填充。
- SD 支持 WAV / FLAC（24/192）/ MP3 / ADTS AAC / M4A AAC；ALAC 不支持；外部 I2S0 通过 SH1.0-10P 输入，UART1 用于配对蓝牙/传输信息。

## 硬件方案

- 完整引脚见 [pinout.xlsx](pinout.xlsx)，主控板方案见 [companion-board-plan.md](companion-board-plan.md)；代码侧统一引脚表见 `user/src/bsp/board_pins.h`。
- I2C 7-bit 地址：UPIIC ES8389=0x13、RDA5807M=0x10、触摸=0x2C；RTCIIC RTC=0x51、QMI8658A=0x6A（ISA0=1）；屏幕驱动 RM690B0 QSPI（无 I2C 地址）。
- 主控 WT0132S31-S1；2.4" AMOLED 450×600（RM690B0 QSPI）；UPIIC（GPIO6/7）=ES8389+RDA5807M+触摸；RTCIIC（GPIO48/47）=RTC+QMI8658A；I2S1（GPIO15–19）=ES8389+模拟麦克风；SDIO=GPIO20–25+SD_CD=GPIO1；SH1.0-10P=I2S0（GPIO49–52）+UART1（GPIO53/54）+2×+5V 输入+2×GND；USB1 FS=FUSB、USB2 HS=HUSB；BQ24075RGTR；WAKEPIN=GPIO0；编码器=GPIO55/56/57；WS2812=GPIO43。
- 显示/LVGL：QSPI 面板脚位 GPIO11/13/14/9→pin18/19/23/24（pin25/26 NC）；全屏 810,000 B/帧；局部刷新+GRAM；内部 SRAM 双条带 21,600 B+驱动/状态≈33,888 B；LVGL heap/任务栈可放 PSRAM。

## USB 规划

- HUSB 当前复合：UAC2 声卡 + CDC 控制台 + HID Consumer + MSC SD 卡；FUSB 固定 USB Serial/JTAG 烧录调试。
- **计划新增（尚未实现）**：USB DFU/DFU Runtime + OTA 复合接口；只由应用内显式命令/WebUI/按键进入，
  与 FUSB ROM 烧录区分，需先规划 OTA 分区、镜像校验/回滚和 DFU 描述符/回调。详见 [usb-plan.md](usb-plan.md)。
- 手柄控制屏幕：后续目标为 **HUSB HS OTG Host + 外部 5V/CC 改板**（独立掌机/模拟器、不接电脑、最低成本）；
  **当前阶段不实现 Host 端口**：功能板未设计 Host 所需的 USB-C CC DFP/DRP + 5V VBUS 输出电路，
  HUSB 保持 Device 复合设备（UAC2/CDC/HID/MSC），不做 2.4G 接收机/手柄 Host 或模式切换。
  后续硬件改板后再补 USB Host/HID Host、模式切换及 RM690B0/LVGL/统一输入层；其他方案见
  [usb-plan.md](usb-plan.md)。

## 迁移来源

- 迁移自 `Rh-i/usbpods_s31` v1.0.9，当前进度见 [porting-status.md](porting-status.md)。
