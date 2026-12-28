# ESP32-S31 Media Player / Audio Router

## 产品目标

- 输入：microSD 本地播放（WAV / FLAC / MP3 / ADTS AAC / M4A AAC，支持中文/Unicode 长文件名）、外部 I2S0+UART1、USB UAC2。
- 输出：蓝牙 A2DP（SBC / AAC / AAC-ELD / LDAC，LHDC 可选编译）与有线 I2S1（最终主控板接 ES8389 内置耳放）。
- HUSB 复合设备：UAC2 + CDC + HID + **USB MSC（SD 卡映射为 U 盘读卡器，可读写）**；开机异步自动挂载 SD 卡，Linux 主机识别为可移动磁盘并已实测挂载/读写（Windows/macOS 暂未适配验证）。
- 最终主控板基于 **WT0132S31-S1**：2.4" QSPI AMOLED（RM690B0）、触摸、ES8389+模拟麦克风、RDA5807、RTC+QMI8658A、microSD、BQ24075RGTR、WS2812、拨轮编码器、SH1.0-10P（I2S0+UART1）、FUSB/HUSB。
- 最终引脚唯一准绳：[user/docs/pinout.xlsx](user/docs/pinout.xlsx)；硬件方案见 [user/docs/companion-board-plan.md](user/docs/companion-board-plan.md)。

## 当前状态

- 已完成 `media_player_s31` 固件移植：SD 卡播放、外部 I2S0+UART1 路由、UAC2、蓝牙 A2DP、有线 I2S1 输出、独占路由与采样率/位深策略。
- 支持格式：WAV / FLAC（24-bit/192k）/ MP3 / ADTS AAC / M4A AAC；ALAC 不支持。
- 采样率策略：有线 I2S1 最高 192k/24；蓝牙最高 96k/24；只降不升，仅蓝牙 44.1k→48k 例外升采样；位深支持 24→16 降低和 16→24 填充。
- 已实现路由命令：`route src usb|i2s|sd`、`route sink bt|wired`、`route fmt <auto|rate> <auto|16|24>`、`route stat`。
- WebUI：概览/诊断/媒体三页；媒体路由总控、蓝牙编码面板、I2S+UART、SD 浏览、有线 I2S、手动折叠/持久化、重连按钮。
- 已修复媒体缓冲/96k FLAC 播放杂音；LHDC 默认关闭（`CONFIG_USBPODS_ENABLE_LHDC=n`）节省内部 RAM；CPU0 负责 SD 解码、CPU1 负责音频输出/蓝牙任务。内部 SRAM 进一步优化：TinyUSB、MSC、媒体 stdio、有线路由、PCM slot、ASRC/HCI 缓冲及低频任务栈迁 PSRAM，5 个编码任务共享 16KiB 内部栈。
- 旋钮编码器交互和外部 I2S 真实源测试待补；最终主控板外设驱动（RM690B0/LVGL、触摸、ES8389、RDA5807、RTC、QMI8658A、BQ24075 等）未实现。

## 开发板测试引脚（WT9932S31-TINY，Kconfig 可改）

> 以下是当前开发板测试固件默认引脚，不代表最终主控板硬件。

- SDIO：D0–D3=GPIO20–23，CLK=GPIO24，CMD=GPIO25。
- I2S0 RX：BCLK=GPIO49、WS=GPIO50、DIN=GPIO51。
- I2S1 TX（当前测试固件）：BCLK=GPIO43、WS=GPIO44、DOUT=GPIO45、MCLK=GPIO35。
- UART1：TX=GPIO52、RX=GPIO53；编码器测试：A/B/S=GPIO38/39/40；WS2812=GPIO19；BOOT=GPIO61。
- FUSB=GPIO33/34（USB Serial/JTAG）；HUSB=模组专用 USB_DP/DM。
- 测试固件三路 I2C：16/17/18、46/47/48、2/3/4（诊断用）；正式主控板改为 UPIIC（GPIO6/7）与 RTCIIC（GPIO48/47）。

## 最终主控板硬件要点（定稿）

- 显示：2.4" AMOLED 450×600 RGB888，RM690B0 QSPI：RESX=GPIO8、D3=GPIO9、CSX=GPIO10、D0=GPIO11、SCLK=GPIO12、D1=GPIO13、D2=GPIO14、TE=GPIO4、AMOLED_EN=GPIO3；面板 QSPI：GPIO11→pin18、GPIO13→pin19、GPIO14→pin23、GPIO9→pin24，pin25/26 NC。
- 触摸：TOUCH_RST=GPIO2、TOUCH_INT=GPIO5，与 ES8389/RDA5807 共用 UPIIC（GPIO6/7）。
- 音频：I2S1 MCLK/BCLK/LRCK/DOUT/DIN=GPIO15–19 → ES8389+模拟麦；RTCIIC（GPIO47/48，4.7k 上拉 3V3）接 RTC+QMI8658A。
- 存储：SDIO GPIO20–25、SD_CD=GPIO1。
- SH1.0-10P：2×+5V 输入、2×GND；I2S0 MCLK/BCLK/WS/DIN=GPIO52/51/50/49；UART1 TX/RX=GPIO53/54。
- USB：USB1 FS=FUSB（GPIO33/34，USB Serial/JTAG）；USB2 HS=HUSB（模组 pin33/34，USB 设备，含 UAC2+CDC+HID+MSC U 盘）。
- 其他：BQ24075RGTR（PGD=GPIO45、CHG=GPIO44、BAT_ADC=GPIO42）；WAKEPIN=GPIO0；编码器 ENCB/ENCS/ENCA=GPIO55/56/57；LEDD/WS2812=GPIO43；GPIO36/37/60/61 strap；GPIO35/38/39/40/46/58/59 NC；pin63 ANT 净空。

## 构建与烧录

```sh
. user/tools/env/env_idf.sh
idf.py build
idf.py -p /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_*-if00 flash monitor
```

子模块：`git submodule update --init --recursive`。

## 控制台命令（HUSB CDC / WebUI / TUI）

- `media` / `mediastat`
- `player [stat]` / `play <file>` / `stop`
- `route [stat|src usb|i2s|sd|sink bt|wired|fmt <auto|rate> <auto|16|24>]`
- `sd [mount|umount|ls|cat|write]`
- `i2s in|out ...`、`i2s loop`
- `uart1 [init|send|read|test]`
- `enc [reset]`

## 文档

- [user/docs/pinout.xlsx](user/docs/pinout.xlsx)：最终主控板引脚分配表（唯一准绳）
- [user/docs/companion-board-plan.md](user/docs/companion-board-plan.md)：主控板硬件方案摘要
- [user/docs/product-plan.md](user/docs/product-plan.md)：需求与路由规划
- [user/docs/porting-status.md](user/docs/porting-status.md)：当前移植/验证状态
- [user/docs/README.md](user/docs/README.md)：user/docs 索引
