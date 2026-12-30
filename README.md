# ESP32-S31 Media Player / Audio Router

## 产品目标

- 输入：microSD 本地播放（WAV / FLAC / MP3 / ADTS AAC / M4A AAC，支持中文/Unicode 长文件名）、外部 I2S0+UART1、USB UAC2。
- 输出：蓝牙 A2DP（SBC / AAC / AAC-ELD / LDAC，LHDC 可选编译）与有线 I2S1（最终主控板接 ES8389 内置耳放）。
- HUSB 复合设备：UAC2 + CDC + HID + **USB MSC（SD 卡映射为 U 盘读卡器，可读写）**；开机异步自动挂载 SD 卡，Linux 主机识别为可移动磁盘并已实测挂载/读写（Windows/macOS 暂未适配验证）。
- 最终主控板基于 **WT0132S31-S1**：2.4" QSPI AMOLED（RM690B0）、触摸、ES8389+模拟麦克风、RDA5807M、RTC+QMI8658A、microSD、BQ24075RGTR、WS2812、拨轮编码器、SH1.0-10P（I2S0+UART1）、FUSB/HUSB。
- 最终引脚唯一准绳：[user/docs/pinout.xlsx](user/docs/pinout.xlsx)；硬件方案见 [user/docs/companion-board-plan.md](user/docs/companion-board-plan.md)。
- 分支约定：`main` = 功能板（WT0132S31-S1 最终主控板，使用本文件/`board_pins.h` 的最终引脚）；`核心板` = 核心板/旧开发板引脚基线（保留原测试引脚配置）。

## 当前状态

- 已完成 `media_player_s31` 固件移植：SD 卡播放、外部 I2S0+UART1 路由、UAC2、蓝牙 A2DP、有线 I2S1 输出、独占路由与采样率/位深策略。
- 支持格式：WAV / FLAC（24-bit/192k）/ MP3 / ADTS AAC / M4A AAC；ALAC 不支持。
- 采样率策略：有线 I2S1 最高 192k/24；蓝牙最高 96k/24；只降不升，仅蓝牙 44.1k→48k 例外升采样；位深支持 24→16 降低和 16→24 填充。
- 已实现路由命令：`route src usb|i2s|sd`、`route sink bt|wired`、`route fmt <auto|rate> <auto|16|24>`、`route stat`。
- WebUI：概览/诊断/媒体三页；媒体路由总控、蓝牙编码面板、I2S+UART、SD 浏览、有线 I2S、手动折叠/持久化、重连按钮。
- 已修复媒体缓冲/96k FLAC 播放杂音；LHDC 默认关闭（`CONFIG_USBPODS_ENABLE_LHDC=n`）节省内部 RAM；CPU0 负责 SD 解码、CPU1 负责音频输出/蓝牙任务。内部 SRAM 进一步优化：TinyUSB、MSC、媒体 stdio、有线路由、PCM slot、ASRC/HCI 缓冲及低频任务栈迁 PSRAM，5 个编码任务共享 16KiB 内部栈。
- 旋钮编码器交互和外部 I2S 真实源测试待补；最终主控板外设驱动（RM690B0/LVGL、触摸、ES8389、RDA5807M、RTC、QMI8658A、BQ24075 等）未实现。

## 板级引脚（已同步到代码）

唯一准绳是 [user/docs/pinout.xlsx](user/docs/pinout.xlsx)。`main/Kconfig.projbuild`、
`sdkconfig.defaults.esp32s31` 与 `user/src/bsp/board_pins.h` 已全部切到最终
WT0132S31-S1 主控板；`board_pins.h` 同时固定声明了尚未接入驱动、但已分配到
最终板的显示/触摸/电源/RTC/QMI8658A/WAKEPIN 等引脚，后续驱动直接引用，避免
再出现魔数或误用 NC/strap。

- SDIO：D0–D3=GPIO20–23、CLK=GPIO24、CMD=GPIO25、SD_CD=GPIO1（Kconfig `MEDIA_SD_CD_GPIO`）。
- I2S0 RX（SH1.0-10P）：DIN=GPIO49、WS=GPIO50、BCLK=GPIO51、MCLK=GPIO52（master 角色才驱动 MCLK）。
- I2S1 TX → ES8389：MCLK=GPIO15、BCLK=GPIO16、WS/LRCK=GPIO17、DOUT=GPIO18；I2S1_DIN=GPIO19 预留给 ES8389 ASDOUT/模拟麦。
- UART1（SH1.0-10P）：TX=GPIO53、RX=GPIO54；拨轮编码器：ENCA=GPIO57、ENCB=GPIO55、ENCS=GPIO56。
- I2C：UPIIC（GPIO6/7）=ES8389+RDA5807M+触摸；RTCIIC（GPIO48/47，4.7k 上拉 3V3）=RTC+QMI8658A。
- 显示/触摸：RM690B0 QSPI：RESX=GPIO8、D3=GPIO9、CSX=GPIO10、D0=GPIO11、SCLK=GPIO12、D1=GPIO13、D2=GPIO14、TE=GPIO4、AMOLED_EN=GPIO3；面板 pin18/19/23/24→GPIO11/13/14/9，pin25/26 NC；TOUCH_RST=GPIO2、TOUCH_INT=GPIO5。
- I2C 器件地址（7-bit）：RTCIIC 上 RTC=**0x51**、QMI8658A=**0x6A**（ISA0=1）；UPIIC 上 ES8389=**0x13**（`0010011b`，AD1=1/AD0=1）、RDA5807M=**0x10**（`0010000b`）、触摸屏=**0x2C**。地址定义见 [user/src/bsp/board_devices.h](user/src/bsp/board_devices.h)，控制台 `i2c dev` 可列出。
- 屏幕控制器：**RM690B0 QSPI** 4-lane，450×600 RGB888；无 I2C 地址；QSPI/控制引脚见 `board_pins.h`（驱动尚未实现）。
- 其他：BQ24075RGTR（PGD=GPIO45、CHG=GPIO44、BAT_ADC=GPIO42）；WAKEPIN=GPIO0；LEDD/WS2812=GPIO43；USB1 FS=FUSB（GPIO33/34，USB Serial/JTAG）；USB2 HS=HUSB（模组 pin33/34）；GPIO36/37/60/61 strap；GPIO35/38/39/40/46/58/59 NC；GPIO26–32/41 保留；pin63 ANT 净空。

> 当前物理开发板若无最终板的 I2S1/I2C/编码器/LED/SD_CD 连接，菜单配置可临时覆盖
> 相应 GPIO；最终主控板使用以上默认值。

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
- [user/docs/usb-plan.md](user/docs/usb-plan.md)：USB 复合设备现状、DFU/OTA 规划与手柄输入方案调研
- [user/docs/README.md](user/docs/README.md)：user/docs 索引
- `user/src/bsp/board_pins.h`：代码侧统一引脚表（与 pinout.xlsx 同步，含未接入驱动的预留引脚）
- `user/src/bsp/board_devices.h`：功能板 I2C 器件地址与 RM690B0 QSPI 屏幕描述
