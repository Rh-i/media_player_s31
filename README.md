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
  - 有线音频（I2S1 TX 到外部 DAC/耳放）+ UART1 控制/状态
- 开发板保留 FUSB（USB Serial/JTAG，烧录/日志）与 HUSB（产品 USB：UAC2+CDC+HID）
- 先用外接旋钮编码器测试控制；带屏副机的 TCA9555、LCD/触摸、PMU/电池等后续接入

## 当前状态

- 已从 `usbpods_s31` v1.0.9（基线 commit `b03726b`）导入固件工程（`CMakeLists.txt`、`main/`、`user/`、`LICENSES/`、子模块）
- **M0**：开发板板级配置（WS2812 GPIO19、FUSB 控制台、HUSB 设备栈）已上板启动
- 已同步 `usbpods_s31` v1.0.10 共享核心改动：LDAC/LHDC 编码包队列各 100 包，共享 PSRAM 包池 91,136 B
- **M0b**：FDK-AAC 组件已同时编译编码器与解码器；`user/src/device/audio/aac_decoder.[ch]` 提供独立解码 handle/锁
  （当前该适配仅保留在 media_player，见 [docs/porting-notes.md](docs/porting-notes.md)）
- **M1**：SD 卡挂载、I2S0 RX、I2S1 TX、UART1、旋钮编码器模块与控制台命令已加入并可构建/上板
- **M2**：新增 `device/audio/audio_route.[ch]`，蓝牙层不再直接依赖 USB 状态查询，USB→蓝牙保持原行为
- **M4 本地播放（已实现）**：`media_player.[ch]` + `media_decoder.[ch]` 支持 SD 卡 WAV / FLAC / MP3 / ADTS AAC 解码，输出到 I2S1（源采样率/位深，最高 192k/24）和蓝牙 A2DP（最高 96k/24，内部重采样/降位深）；控制台 `player/play <file>/stop`（`aac` 旧命令保留别名）
- **WebUI 媒体与外设页**：WebUI 详细参数新增「媒体 / Media」页，可挂载 SD、面包屑浏览目录、读取文件内容（文本+十六进制）、播放/停止支持的音频格式；显示并控制 I2S0 输入（含 UART1 协商）、I2S1 输出、UART1 状态/发送/读取
- **外部 I2S0 输入路由**：I2S0 RX 同时送 I2S1 有线输出和蓝牙 A2DP；UART1 协议 `SET I2S RATE <hz> BITS <16|24> ROLE <master|slave>`（外部回 `OK`/`ERR`）
- **采样率策略**：有线 I2S1 最高 192k/24；蓝牙最高 96k/24（SBC/AAC/AAC-ELD 48k/16）；SD 文件按输出上限向下重采样，不向上采样；外部 I2S 输入通过 UART1 协调采样率
- 尚未实现：USB→有线输出路由、蓝牙/有线切换、旋钮编码器交互、外部 I2S 输入超过 192k 的降采样

## 开发板引脚（开发板默认，Kconfig 可改）

- SDMMC slot0 4-bit：D0=IO20, D1=IO21, D2=IO22, D3=IO23, CLK=IO24, CMD=IO25；片上 LDO1 1.8 V；板上 3.3 V 供电
- I2S0 输入（RX）：BCLK=IO48, WS=IO49, DIN=IO50（默认 slave，可配 master，最高 192k/24，可通过 UART1 协调外部源采样率）
- I2S1 输出（TX，到外部 DAC/耳放）：BCLK=IO42, WS=IO46, DOUT=IO56（master，最高 192k/24）
- UART1（外部控制/状态）：TX=IO51, RX=IO52
- 旋钮编码器：当前禁用（Kconfig 引脚为 -1）；最终副机走 TCA9555 P05–P07，操作通过 WebUI/控制台
- WS2812：IO19（单颗）；BOOT：IO61；FUSB/HUSB 见开发板说明
- 开发板 WT9932S31-TINY 的 GPIO46–57 位于 U5（DVP 2x9 排针，未焊接）/DVP FPC 区域，使用 I2S0/I2S1/UART1 需焊接 U5 或从焊盘引线
- 完整引脚规划见 [docs/pinout.html](docs/pinout.html) 与 [docs/companion-board-plan.md](docs/companion-board-plan.md)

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
- `player [stat]` / `play <file>` / `stop`：播放 SD 卡音频（`.aac` 仅 ADTS、`.wav`、`.flac`、`.mp3`）；`aac` 为兼容别名
- `sd [mount|umount|ls|cat|write]`
- `i2s in [stat|start <rate> <16|24> <master|slave>|sync <rate> <16|24> <master|slave> [ms]|role master|slave|fmt <rate> <16|24>|read|stop]`
- `i2s out [stat|fmt <rate> <16|24>|vol <0-100>|tone <hz> <ms>|stop]`
- `i2s loop <rate> <16|24> <ms>`（需将 I2S1 BCLK/WS/DOUT 接到 I2S0 BCLK/WS/DIN）
- `uart1 [init [baud]|send <text>|read [ms]|test <text>]`
- `enc [reset]`

## 文档

- [docs/product-plan.md](docs/product-plan.md)：三源两输出需求与路由规划
- [docs/porting-notes.md](docs/porting-notes.md)：移植基线、共享改动、开发板验证与下一步
- [docs/companion-board-plan.md](docs/companion-board-plan.md)：方屏副机硬件方案（后续）
- [docs/pinout.html](docs/pinout.html)：可交互的 ESP32-S31 64-pin 副机引脚图
- `user/docs/`：从 USBPods 迁入的布局、开发环境、测试与审查文档（仍以 USB 声卡为主）
