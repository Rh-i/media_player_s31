# ESP32-S31 Media Player / Audio Router

这是新产品的独立工程目录。当前阶段以 **WT9932S31-TINY 开发板**（无屏幕）做固件原型：
从 `usbpods_s31` v1.0.9 迁入 USB 声卡 → 蓝牙 A2DP 核心，逐步扩展 SD / 外部 I2S / 有线音频与 UART。

## 产品目标

- 输入源（三种）：
  - SD 卡本地播放（WAV / FLAC / MP3 / AAC）
  - 外部 I2S 音频输入（I2S0，角色可配，最高 192k/24）
  - USB 音频输入（HUSB UAC2）
- 输出（两类）：
  - 蓝牙 A2DP 输出
  - 有线音频（最终双板硬件：I2S1 → 上板 ES8389 内置耳放 → 3.5mm 耳机座；当前开发板测试用外部 I2S DAC/耳放）+ UART1 控制/状态
- 开发板保留 FUSB（USB Serial/JTAG，烧录/日志）与 HUSB（产品 USB：UAC2+CDC+HID）；最终双板硬件将 FUSB 的 USB1P1_DN/DP（模组 pin35/36，GPIO33/34 焊盘）拉到独立 USB-C，不再使用 UART0 + CH343P，GPIO58/59 释放（当前暂不使用）
- 先用外接旋钮编码器测试控制；最终双板硬件：2.4" QSPI AMOLED 450×600 RGB888（RM690B0/GTW623）、BV6820A、ES8389（音频/耳放）、TCA9555（下板）、QMI8658A、BQ24075/TPS63802，两颗 36P 0.4mm BTB 连接上下板
- 硬件方案文档：[user/docs/pinout.xlsx](user/docs/pinout.xlsx)（最终引脚分配，唯一准绳）、[user/docs/companion-board-plan.md](user/docs/companion-board-plan.md)、[user/docs/screen-subsystem-schematic.md](user/docs/screen-subsystem-schematic.md)

## 当前状态

- 已从 `usbpods_s31` v1.0.9（基线 commit `b03726b`）导入固件工程（`CMakeLists.txt`、`main/`、`user/`、`LICENSES/`、子模块）
- **M0**：开发板板级配置（WS2812 GPIO19、FUSB 控制台、HUSB 设备栈）已上板启动
- 已同步 `usbpods_s31` v1.0.10 共享核心改动：LDAC/LHDC 编码包队列各 100 包，共享 PSRAM 包池 91,136 B
- **M0b**：FDK-AAC 组件已同时编译编码器与解码器；`user/src/device/audio/aac_decoder.[ch]` 提供独立解码 handle/锁
  （当前该适配仅保留在 media_player，见 [user/docs/porting-notes.md](user/docs/porting-notes.md)）
- **M1**：SD 卡挂载、I2S0 RX、I2S1 TX、UART1、旋钮编码器模块与控制台命令已加入并可构建/上板
- **M2**：新增 `device/audio/audio_route.[ch]`，蓝牙层不再直接依赖 USB 状态查询，USB→蓝牙保持原行为
- **M4 本地播放（已实现）**：`media_player.[ch]` + `media_decoder.[ch]` 支持 SD 卡 WAV / FLAC / MP3 / ADTS AAC / M4A(MP4 AAC) 解码；按路由所选 sink 独占输出到 I2S1（最高 192k/24）或蓝牙 A2DP（最高 96k/24）；控制台 `player/play <file>/stop`（`aac` 旧命令保留别名）
- **WebUI 媒体与外设页**：顶栏 sticky 常驻；详细参数合并为「概览 / 诊断 / 媒体」三页；「媒体」页顶部紧凑总控为左输入（UAC2 / I2S+UART / SD）右输出（蓝牙 A2DP / 有线 I2S），显示输入/输出 kHz/bit 与蓝牙 codec 状态；UAC2 仅作为总控输入选项，无独立面板；蓝牙编码设置（原「编码设置」页）收入媒体页的「蓝牙编码与格式」两栏面板（左：编码与格式；右：当前连接 + 发射；UAC2 主机输入格式已移至路由输入区，不改变文字大小），设备管理不再在该面板显示；其余面板（I2S+UART、SD、有线 I2S）及编码面板均为**单列纵向顺序**并手动折叠（默认全展开、localStorage 持久化、永不自动收起），整体内边距/控件更紧凑；可挂载 SD、面包屑浏览目录、读取文件内容、播放/停止 WAV/FLAC/MP3/AAC(ADTS)/M4A
- **外部 I2S0 输入路由**：I2S0 RX 同时送 I2S1 有线输出和蓝牙 A2DP；UART1 协议 `SET I2S RATE <hz> BITS <16|24> ROLE <master|slave>`（外部回 `OK`/`ERR`）
- **采样率/位深策略**：有线 I2S1 最高 192k/24；蓝牙最高 96k/24（SBC/AAC/AAC-ELD 48k/16）；所有路径只降采样不升采样，唯一例外是蓝牙输出 44.1k→48k；有线目标高于输入时无效/静音并提示；位深可 24→16 降或 16→24 填充；外部 I2S 输入通过 UART1 协调采样率
- **独占路由与 USB→有线路由**：`route src usb|i2s|sd`、`route sink bt|wired`、`route fmt <auto|rate> <auto|16|24>`、`route stat`；UAC2→有线 I2S1 已实现（ISR 入环 + CPU1 路由任务重采样/写出；HS UAC2 最高 192k/24）；SD/I2S 只写所选 sink；`.m4a` 仅支持 AAC 音轨（ALAC 不支持）
- **LHDC 可选编译与内部 RAM**：`CONFIG_USBPODS_ENABLE_LHDC`（`idf.py menuconfig` → `USBPods Features`，或 `sdkconfig.defaults.local` 写 `CONFIG_USBPODS_ENABLE_LHDC=y`）默认关闭，关闭时不编译 Rust LHDC 编码器（省约 27 KiB 静态内部 SRAM 与 ~80 KiB 固件体积），WebUI/TUI 自动隐藏 LHDC；LDAC 槽位池由 96 槽（72 KiB）缩到 32 槽（24 KiB），LDAC 连接/播放时内部 SRAM 最大连续块约 124–129 KiB
- **SD 播放流畅性修复**：媒体文件使用 16 KiB 内部 DMA 缓冲（`media_io`）替代 picolibc 默认 128 B stdio 缓冲，WAV/FLAC/MP3 改缓冲回调、M4A 连续帧不再逐帧 `fseek`；30 s 96k/24 WAV→LDAC 96k/24 完整播放，`push_drops=0`、`send_fails=0`
- 尚未实现：旋钮编码器交互、外部 I2S 输入超过 192k 的降采样

## 开发板引脚（当前 WT9932S31-TINY 测试固件默认，Kconfig 可改）

> 以下是**当前开发板测试固件**默认引脚，不代表最终双板硬件；最终硬件方案见
> [user/docs/pinout.xlsx](user/docs/pinout.xlsx) 和下文“最终双板硬件方案（定稿）”。

- SDMMC slot0 4-bit：D0=IO20, D1=IO21, D2=IO22, D3=IO23, CLK=IO24, CMD=IO25；开发板 3.3V 供电
- I2S0 输入（RX）：BCLK=IO49, WS=IO50, DIN=IO51（当前测试固件默认；默认 slave，可配 master，最高 192k/24）
- I2S1 输出（TX，外接 DAC/耳放测试）：**当前测试固件** BCLK=IO43, WS=IO44, DOUT=IO45, MCLK=IO35（master，最高 192k/24；均 <47，便于杜邦线接 CS4344）
- UART1（开发板测试）：TX=IO52, RX=IO53
- 旋钮编码器（开发板测试）：A=GPIO38、B=GPIO39、S=GPIO40（PCNT + 按键）；外接编码器后可用 `enc` 测试
- 双板测试诊断：控制台 `i2c` 命令（`i2c` / `i2c scan` / `i2c get` / `i2c set`）；当前测试固件仍保留三路 I2C 配置（见 `sdkconfig.defaults.esp32s31`），正式双板按最终方案改为 IIC1/IIC2 两路
- WS2812：IO19（单颗，开发板）；BOOT：IO61；FUSB/HUSB 见开发板说明
- 开发板 WT9932S31-TINY 的 GPIO46–57 位于 U5（DVP 2x9 排针，未焊接）/DVP FPC 区域，使用 I2S0/UART1 等测试脚需焊接 U5 或从焊盘引线

## 最终双板硬件方案（定稿）

> 完整逐脚定义、BTB 脚位、上下板连接、GPIO 复位/复用说明见 [user/docs/pinout.xlsx](user/docs/pinout.xlsx)；
> 方案总览见 [user/docs/companion-board-plan.md](user/docs/companion-board-plan.md)，屏幕/音频/TCA 网络表见 [user/docs/screen-subsystem-schematic.md](user/docs/screen-subsystem-schematic.md)。

- **结构**：上下两块 PCB（约 38×51 mm）正面对贴，两颗 **36P（2×18）0.4 mm BTB**：**BTB-T 在上边、BTB-L 在左边**；下板 S31 模组（WT0132S31-S1）居中靠上并**顺时针旋转 90°**。
- **BTB-T 上边 36P**：高速组 10 根（IIC2 GPIO3/4、IIC1 GPIO6/7、QSPI6 GPIO9–14，每根 B 排正对 GND）+ 列 11 整列 GND 隔离 + 慢速组 6 根（SW_WAKE GPIO2、TOUCH_INT GPIO5、LCD_RESX GPIO8、AMOLED_EN GPIO55、TOUCH_RST GPIO56、SD_CD GPIO57）+ +3V3_DISP×3 + GND×17。
- **BTB-L 左边 36P**：I2S1 GPIO15–19、SDIO GPIO20–25、LCD_TE GPIO35（每根信号 B 排正对 GND）+ +3V3_AUD×2、VSYS_SW、+3V3_SD×2 + GND×19。
- **模组 pin28–31**（GND/3V3/3V3/GND）不收入 BTB，直接接模组电源/地铜皮。
- **上板内容**：2.4" AMOLED 正面粘接；背面 51P FPC、BV6820A、GTW623 触摸、microSD 卡座、ES8389 + 3.5mm 耳机座 + 模拟麦、上板电源管理（限流/eFuse + TPS7A2033 + 去耦）；**无上板 IO 扩展芯片**。
- **下板内容**：S31、BTB-T/BTB-L、FUSB/HUSB USB-C、SH1.0-10P（I2S0+UART1，下板正面右侧靠上）、按钮/编码器、IPEX 天线、TCA9555 0x20、QMI8658A 0x6A/0x6B（无 INT）、BQ24075、TPS63802、电池座、SW_PWR/Q1。
- **最终引脚分配**（完整表见 xlsx）：
  - QSPI AMOLED：SPI2 固定 IO_MUX GPIO9–14；面板：GPIO11(DQ0)→pin18、GPIO13(DQ1)→pin19、GPIO14(DQ2)→pin23、GPIO9(DQ3)→pin24、GPIO10=CSX→pin21、GPIO12=SCLK→pin20；pin25/26 NC；RESX=GPIO8→pin15；TE=GPIO35→pin13；AMOLED_EN=GPIO55；TOUCH_RST=GPIO56；SD_CD=GPIO57。
  - IIC1 触摸：GPIO6/7 + TOUCH_INT GPIO5；IIC2 其他：GPIO3/4（下板 TCA9555 0x20 + QMI8658A 0x6A/0x6B；上板 ES8389 0x10）。
  - ES8389：I2S1 MCLK=15、BCLK=16、LRCK=17、DOUT=18、DIN=19；IIC2 地址 0x10；AVDD=+3V3_DAC，DVDD/PVDD=+3V3_AUD。
  - SDIO：GPIO20–25（上板 SD 卡座）；SD_CD=GPIO57。
  - 下板本地：GPIO0/1 32k 晶振；FUSB GPIO33/34（模组 pin35/36）；HUSB 模组 pin33/34（USB_DP/DM）；编码器 A/B=GPIO38/39；TCA_INT=GPIO40；BAT_ADC=GPIO42；SH1.0-10P（2×+5V、2×GND、4–10 脚为 GPIO43–48：I2S0 MCLK/BCLK/WS/DIN + UART1 TX/RX）；GPIO36/37/60/61 strap。
  - 空闲/暂不使用：GPIO49–54 空闲（49–53 clean HP；54 pad JTAG MTDO）；**GPIO58–61 暂不使用**（原 UART0/BOOT strap，不接 BTB）。
  - 统计：42 已分配（跨板 BTB 28 + 下板本地 14）+ 12 空闲 + 8 保留/NC。
- **电源**：下板 BQ24075 + TPS63802 提供 VSYS_SW/系统电源；上板限流/eFuse 产生 +3V3_DISP（600–800mA）、+3V3_AUD（300–500mA）、+3V3_SD（300mA）；TPS7A2033 从 VSYS_SW 产生 +3V3_DAC 供 ES8389 AVDD。
- **射频**：模组 pin63=ANT；顺时针旋转90°后位于模组右边靠上，IPEX 外置天线，50Ω 匹配。
- **GPIO55–57 注意**：原 pad JTAG MTCK/MTDI/MTMS；默认 eFuse JTAG 源为 USB Serial/JTAG（GPIO37 10k 上拉保持高），不启用 pad JTAG；内部弱上/下拉（约45kΩ）复位默认关闭，复位电平由外部 100k/3.3k/10k 电阻决定。

## 构建与烧录

```sh
. user/tools/env/env_idf.sh      # 按本机 IDF 路径生成/修改该本地脚本
idf.py build
# FUSB 为 USB Serial/JTAG 调试/烧录口；HUSB 为产品口（cafe:7015）
idf.py -p /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_*-if00 flash monitor
```

子模块需先初始化（`git submodule update --init --recursive`）；`managed_components` 由组件管理器按 `dependencies.lock` 生成。

## SD 卡引脚（WT9932S31-TINY）

- SDMMC slot0 固定 IOMUX：D0=GPIO20、D1=GPIO21、D2=GPIO22、D3=GPIO23、CLK=GPIO24、CMD=GPIO25
- 板载 3.3 V 给卡供电；SD pad 由片上 LDO channel 1 供 1.8 V；无 CD/WP 引脚
- WebUI 媒体页点「挂载」或控制台 `sd mount`；当前实测 `sd mount` 返回 `ESP_ERR_TIMEOUT (263)`，需要确认 TF 卡已插入且接触良好

## 控制台测试命令（HUSB CDC / WebUI / TUI）

- `media` / `mediastat`：查看各外设状态
- `player [stat]` / `play <file>` / `stop`：播放 SD 卡音频（`.aac` 仅 ADTS、`.m4a` MP4 AAC、`.wav`、`.flac`、`.mp3`）；`aac` 为兼容别名
- `route [stat|src usb|i2s|sd|sink bt|wired|fmt <auto|rate> <auto|16|24>]`：独占输入/输出路由与有线目标格式
- `sd [mount|umount|ls|cat|write]`
- `i2s in [stat|start <rate> <16|24> <master|slave>|sync <rate> <16|24> <master|slave> [ms]|role master|slave|fmt <rate> <16|24>|read|stop]`
- `i2s out [stat|fmt <rate> <16|24>|vol <0-100>|tone <hz> <ms>|stop]`
- `i2s loop <rate> <16|24> <ms>`（需将 I2S1 BCLK/WS/DOUT 接到 I2S0 BCLK/WS/DIN）
- `uart1 [init [baud]|send <text>|read [ms]|test <text>]`
- `enc [reset]`

## 文档

- [user/docs/product-plan.md](user/docs/product-plan.md)：三源两输出需求与路由规划
- [user/docs/porting-notes.md](user/docs/porting-notes.md)：移植基线、共享改动、开发板验证与下一步
- [user/docs/companion-board-plan.md](user/docs/companion-board-plan.md)：最终双板硬件方案（定稿）
- [user/docs/pinout.xlsx](user/docs/pinout.xlsx)：最终双板引脚分配表（BTB / 上下板 / GPIO / 模组64P / 复用与复位 / 接口）— **唯一准绳**
- `user/docs/`：从 USBPods 迁入的布局、开发环境、测试与审查文档（仍以 USB 声卡为主）
