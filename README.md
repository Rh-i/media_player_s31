# ESP32-S31 Media Player / Audio Router

这是新产品的独立工程目录，当前阶段**只有文档/硬件规划，不含固件代码**。

## 产品目标

- 输入源（三种）：
  - SD 卡本地播放
  - 外部 I2S 音频输入
  - USB 音频输入
- 输出（两类）：
  - I2S / 其他协议到耳放或 DAC 的有线输出
  - 蓝牙 A2DP 输出

## 当前状态

- 从 `usbpods_s31` v1.0.9 工程迁入方屏副机硬件方案与引脚图。
- 下一步先完成需求/架构/硬件确认，再建立固件工程和代码。
- 本目录暂不包含 CMake、sdkconfig、源码或驱动。

## 文档

- [docs/product-plan.md](docs/product-plan.md)：三源两输出需求与路由矩阵、迁移说明
- [docs/companion-board-plan.md](docs/companion-board-plan.md)：方屏副机硬件方案（SDIO、I2S、UART1、屏幕、TCA9555、供电/烧录）
- [docs/pinout.html](docs/pinout.html)：可交互的 ESP32-S31 64-pin 副机引脚图（浏览器直接打开）
