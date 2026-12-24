# 移植工作总览（2026-12-18）

本文档记录 `media_player_s31` 从 `usbpods_s31` 移植到 WT9932S31-TINY 开发板的当前进度、引脚分配、代码改动和验证结果。

> **硬件方案已定稿（2026-12-22）**：最终双板方案为上下两块 PCB + 两颗 36P（2×18）0.4mm BTB（BTB-T 上边 / BTB-L 左边），S31 模组顺时针旋转90°；无上板 IO 扩展；GPIO55/56/57 = AMOLED_EN/TOUCH_RST/SD_CD；GPIO58–61 暂不使用。完整引脚/上下板/BTB/复用与复位表见 [user/docs/pinout.xlsx](pinout.xlsx)，总览见 [companion-board-plan.md](companion-board-plan.md) 与 [screen-subsystem-schematic.md](screen-subsystem-schematic.md)。本文中的开发板测试记录保留为历史/当前固件验证参考，最终硬件以 xlsx 为准。

## 1. 一句话总结

- 已把 `usbpods_s31` v1.0.9 的完整 ESP-IDF 工程导入 `media_player_s31`，并同步了 `usbpods_s31` v1.0.10 的蓝牙发送包队列调整。
- 已在无屏幕开发板（WT9932S31-TINY）上加入 SD 卡、I2S0 输入、I2S1 有线输出、UART1、旋钮编码器的驱动和控制台测试命令。
- 已加入 FDK-AAC 解码支持和 ADTS `.aac` 文件播放路径（SD → I2S1 / 蓝牙 A2DP）。
- 已把蓝牙层对 USB 的直接依赖改成 `audio_route` 路由层接口，为后续 SD/I2S 多音源和有线输出做准备。
- 尚未实现：USB→有线输出路由、WAV/FLAC/MP3 解码、外部 I2S 输入路由、完整旋钮交互；多项功能还需上板验证。

## 2. 两个仓库的当前状态

### usbpods_s31

- 当前分支 `main`，工作区干净，最新提交：
  - `43793de push todolist`：roadmap 增加 VHCI 同步转异步待办
  - `d1aabe3 release: v1.0.10`：LDAC/LHDC 编码包队列各改为 100 包，共享 PSRAM 包池保持 91,136 B；更新注释、测试、WebUI 版本 `1.0.10` 和 `user/docs/`
- 初始基线：`b03726b`（v1.0.9 最终版，tag `v1.0.9` = `354382f`）
- 当前 usbpods v1.0.10 **不包含** AAC 解码器改动；FDK-AAC 解码编译适配和 `device/audio/aac_decoder.*` 只保留在 `media_player_s31`

### media_player_s31

- 基线文档提交：`301cb5c docs: initialize s31 media player planning docs`
- 导入和新增代码都在工作区，**尚未 git commit**（全部为未提交/未跟踪或已暂存子模块的状态）
- 子模块已固定到与 usbpods 相同的版本：
  - `user/third_party/btstack`：`b390176`（Rh-i/btstack 分支 `usbpods-s31-v1.8.3-fixes`）
  - `user/third_party/fdk-aac`：`716f439`（v2.0.3）
  - `user/third_party/ldacBT`：`fbffba4` + 嵌套 `libldac` `82b6a1a`
- 已同步 usbpods v1.0.10：
  - `LDAC_PKT_QUEUE=100`、`LHDC_PKT_QUEUE=100`、`CODEC_PKT_POOL_BYTES=91136`
  - `codec_pkt_pool.c/.h`、`bt_core_mode.c` 注释
  - `user/tools/tests/test_host_tools.py` 断言
  - WebUI 版本号 `1.0.10`、内存页显示 `91136`
  - `user/docs/` 中 `layout.md`、`review.md`、`roadmap.md`、`testing/headsets.md`

## 3. 引脚分配

### 3.1 最终双板硬件方案（定稿，详见 user/docs/pinout.xlsx）

- **结构**：上下两块 PCB（约 38×51 mm）正面对贴；**BTB-T 上边 36P（2×18）0.4mm**、**BTB-L 左边 36P（2×18）0.4mm**；WT0132S31-S1 模组在下板正面居中靠上并**顺时针旋转 90°**。
- **BTB-T（上边）**：高速 10 根（IIC2 GPIO3/4、IIC1 GPIO6/7、QSPI6 GPIO9–14；每根 A 信号/B 正对 GND）+ 列11 整列 GND 隔离 + 慢速 6 根（A12 SW_WAKE GPIO2、B12 TOUCH_INT GPIO5、A13 LCD_RESX GPIO8、B13 AMOLED_EN GPIO55、A14 TOUCH_RST GPIO56、B14 SD_CD GPIO57）+ +3V3_DISP×3（A15/B15/A16）+ GND×17。
- **BTB-L（左边）**：I2S1 GPIO15–19（A1–A5）、SDIO GPIO20–25（A6–A11）、LCD_TE GPIO35（A12），每根信号 B 排正对 GND；+3V3_AUD×2（A13/B13）、VSYS_SW（A14）、+3V3_SD×2（B14/A15）；GND×19。
- **模组电源脚**：pin28=GND、pin29/30=3V3、pin31=GND，不收入 BTB，直接接模块电源/地铜皮。
- **上板**：2.4" AMOLED（QSPI SPI2 固定 IO_MUX GPIO9–14：GPIO11→pin18、GPIO13→pin19、GPIO14→pin23、GPIO9→pin24，pin25/26 NC；RESX=GPIO8；TE=GPIO35；AMOLED_EN=GPIO55；IM[1:0]=10）、51P FPC、BV6820A、GTW623 触摸（IIC1 GPIO6/7 + INT GPIO5 + RST GPIO56）、microSD（SDIO GPIO20–25 + SD_CD GPIO57）、ES8389（I2S1 GPIO15–19 + IIC2 GPIO3/4，地址 0x10；AVDD=+3V3_DAC，DVDD/PVDD=+3V3_AUD；3.5mm 耳机座 + 模拟麦）、上板电源管理（限流/eFuse + TPS7A2033 + 去耦）；**无上板 IO 扩展芯片**。
- **下板**：S31、BTB-T/BTB-L、FUSB（GPIO33/34→模组 pin35/36，USB Serial/JTAG）、HUSB（模组 pin33/34 USB_DP/DM）、SH1.0-10P（2×+5V、2×GND；GPIO43–48：I2S0 MCLK/BCLK/WS/DIN + UART1 TX/RX；下板正面右侧靠上）、按钮/编码器（A/B=GPIO38/39）、IPEX 天线（pin63，旋转后右边靠上）、TCA9555 0x20（IIC2 + INT=GPIO40；P00=BACK_BTN、P11=BTN1、P12=BTN2、P15=ENC_S、P10=STAT_LED、P07=USB_VBUS_DET、P06=PMIC_IRQ 可选）、QMI8658A 0x6A/0x6B（IIC2，无 INT）、BQ24075 + TPS63802 + 电池座 + SW_PWR/Q1、GPIO42=BAT_ADC（100k/100k+0.1µF）、GPIO0/1=32.768kHz 晶振。
- **其他 GPIO**：GPIO2=SW_WAKE（经 BTB-T A12）；GPIO36/37=strap（GPIO37 10k 上拉保持高选 USB Serial/JTAG）；GPIO49–54 空闲（49–53 clean HP；54 原 pad JTAG MTDO）；**GPIO58–61 暂不使用**（原 UART0 TXD/RXD、boot/download strap，不接 BTB）；GPIO56/57 同 55 原 pad JTAG，默认 eFuse JTAG 源=USB Serial/JTAG，pad JTAG 不启用，复位默认无内部上下拉，由外部 100k/3.3k/10k 电阻决定。
- **GPIO 统计**：62 GPIO = **42 已分配（跨板 BTB 28 + 下板本地 14）+ 12 空闲 + 8 保留/NC**；模组 64 脚 = 54 GPIO + 10 专用脚。
- **电源**：下板 BQ24075 + TPS63802；上板 +3V3_DISP（600–800mA）、+3V3_AUD（300–500mA）、+3V3_SD（300mA）限流；TPS7A2033 由 VSYS_SW（BTB-L A14）产生 +3V3_DAC 供 ES8389 AVDD。
- 详细逐脚/复位/复用/BTB 及上板/下板信号连接见 [user/docs/pinout.xlsx](pinout.xlsx)。

### 3.2 当前 WT9932S31-TINY 开发板测试固件引脚（sdkconfig 默认，Kconfig 可改）

以下为当前开发板固件默认配置，**不代表最终双板硬件**；正式板打样后按最终方案修改 Kconfig/sdkconfig：

| GPIO | 当前开发板测试用途 | 配置项/说明 |
|---|---|---|
| 20–25 | SDMMC slot0 D0–D3/CLK/CMD | `sd_card.c` 固定 IOMUX；开发板 3.3V 供电 |
| 49 / 50 / 51 | I2S0 RX BCLK / WS / DIN | `CONFIG_MEDIA_I2S_IN_*_GPIO`；默认 slave，可切 master |
| 52 / 53 | UART1 TX / RX | `CONFIG_MEDIA_UART_EXT_*_GPIO` |
| 43 / 44 / 45 / 35 | I2S1 TX BCLK / WS / DOUT / MCLK（测试固件） | `CONFIG_MEDIA_I2S_OUT_*_GPIO`；方便接 CS4344；**最终硬件 I2S1 为 GPIO15–19（ES8389）** |
| 38 / 39 / 40 | 编码器 A / B / 按键 S（测试固件） | `CONFIG_MEDIA_ENC_*_GPIO`；**最终硬件 A/B=38/39，S=TCA P15** |
| 19 | WS2812 状态灯（开发板） | `CONFIG_USBPODS_LED_GPIO=19` |
| 16 / 17 / 18 | 测试 I2C0（触摸诊断） | `CONFIG_MEDIA_I2C0_*`；**最终硬件触摸 IIC1=GPIO6/7 + INT GPIO5** |
| 46 / 47 / 48 | 测试 I2C1（SDA/SCL/INT） | `CONFIG_MEDIA_I2C1_*`；**最终硬件 IIC2=GPIO3/4，TCA9555 INT=GPIO40** |
| 2 / 3 / 4 | 测试 LP I2C（SCL/SDA/INT） | `CONFIG_MEDIA_I2C_LP_*`；诊断用；最终硬件 GPIO2=SW_WAKE，GPIO3/4=IIC2 |
| 33 / 34 | FUSB USB1P1_DN/DP（模组 pin35/36） | USB Serial/JTAG 烧录/日志 |
| 模块 pin33/34 | HUSB USB_DP/DM | High-Speed USB OTG（UAC2+CDC+HID） |
| 61 | BOOT 键/下载 strap（开发板） | 当前开发板按钮；**最终硬件 GPIO61 暂不使用，保留 strap 说明** |

说明：当前测试固件的三路 I2C（GPIO16/17/18、46/47/48、2/3/4）、I2S0 49/50/51、UART1 52/53、I2S1 43/44/45+35 仅用于开发板 bring-up/诊断；最终双板引脚见 3.1 与 `pinout.xlsx`。

## 4. 已实现的功能模块

| 模块 | 文件 | 作用 | 状态 |
|---|---|---|---|
| SD 卡挂载 | `user/src/device/storage/sd_card.[ch]` | SDMMC slot0 4-bit + LDO1 + FATFS 挂载 `/sdcard` | 代码完成，待插卡验证 |
| I2S0 输入 | `user/src/device/audio/i2s_in.[ch]` | 标准 I2S RX，16/24-bit，角色可配，最高 96k | 代码完成，可启动/读取 |
| I2S1 有线输出 | `user/src/device/audio/i2s_out.[ch]` | 标准 I2S TX，16/24-bit，软件音量 0..100 | 代码完成，正弦音测试通过 |
| UART1 外部串口 | `user/src/device/uart/uart_ext.[ch]` | UART1 初始化、收发、清空 | 代码完成，可发送 |
| 旋钮编码器 | `user/src/device/input/rotary_encoder.[ch]` | PCNT 正交计数 + 按键 GPIO | 代码完成，初始化通过 |
| 路由层 | `user/src/device/audio/audio_route.[ch]` | 音源/输出选择、SD 播放状态、蓝牙 PCM 推送、USB 兼容适配 | USB 路径已完成；SD 仅接 AAC；有线 sink 未接 |
| AAC 解码适配 | `user/src/device/audio/aac_decoder.[ch]` | FDK-AAC ADTS 解码，独立 handle/锁，输出 16-bit 立体声 PCM | 代码完成，未上板验证 |
| AAC 文件播放 | `user/src/device/audio/aac_player.[ch]` | SD 文件读取 → 解码 → I2S1 与蓝牙 slot 池，带错误重同步/统计 | 代码完成，未上板验证 |
| 媒体任务 | `user/src/tasks/media_task.c` | CPU0 优先级 3、16 KiB 栈，运行 `aac_player_worker()` | 已创建 |
| 控制台命令 | `user/src/usbpods_console/console_cmd_media.c` | `media/sd/i2s/uart1/enc/aac` 测试命令 | 大部分命令已上板测试 |
| FDK-AAC 解码编译 | `user/components/fdk-aac/CMakeLists.txt` | 编码器之外编译 libAACdec/libMpegTPDec/libSBRdec/libSACdec/libDRCdec | 构建通过 |
| 蓝牙路由钩子 | `a2dp_pump.c`、`btstack_avdtp_source.c/.h`、5 个 codec | 用路由层替代直接查询 USB；增加非 USB 源推 PCM/启动流接口 | 构建通过，USB→BT 待回归 |
| v1.0.10 同步 | `codec_ldac.c`、`codec_lhdc.c`、`codec_pkt_pool.*` 等 | LDAC/LHDC 各 100 包、91,136 B PSRAM 池、WebUI/测试/文档 | 已同步，构建和单测通过 |

## 5. 主要代码改动清单

### 新增文件

| 文件 | 约行数 | 说明 |
|---|---:|---|
| `user/src/device/audio/aac_decoder.[ch]` | 125 + 头文件 | FDK-AAC 解码适配层 |
| `user/src/device/audio/aac_player.[ch]` | 377 + 头文件 | ADTS AAC 文件播放 |
| `user/src/device/audio/audio_route.[ch]` | 119 + 头文件 | 音源/输出路由层 |
| `user/src/device/audio/i2s_in.[ch]` | 209 + 头文件 | I2S0 输入驱动 |
| `user/src/device/audio/i2s_out.[ch]` | 275 + 头文件 | I2S1 输出驱动 |
| `user/src/device/storage/sd_card.[ch]` | 138 + 头文件 | TF 卡挂载 |
| `user/src/device/uart/uart_ext.[ch]` | 93 + 头文件 | UART1 驱动 |
| `user/src/device/input/rotary_encoder.[ch]` | 141 + 头文件 | 旋钮编码器驱动 |
| `user/src/tasks/media_task.c` | 20 | 媒体任务入口 |
| `user/src/usbpods_console/console_cmd_media.c` | 629 | 外设测试控制台命令 |
| `user/docs/porting-notes.md`、`user/docs/porting-status.md` | — | 移植记录和本文档 |

### 修改的已有文件

- 工程/板级：
  - `main/Kconfig.projbuild`：LED 默认值改 19/-1；新增 `MEDIA_*` 引脚配置项
  - `sdkconfig.defaults.esp32s31`：WS2812 改为 GPIO19、备用 -1
  - `user/main/board/board_init.cpp`：初始化 I2S0 RX、I2S1 TX、UART1、旋钮编码器
  - `user/main/app/app.cpp`：初始化路由与 AAC 播放器，创建 `media_task`
  - `user/src/tasks/task.hpp`、`user/src/tasks/CMakeLists.txt`：声明/登记 `media_task`
  - `user/src/device/CMakeLists.txt`：加入 `audio/input/storage/uart` 源目录和 IDF 驱动依赖
  - `user/components/fdk-aac/CMakeLists.txt`：加入 FDK-AAC 解码所需源文件与头文件路径
- 蓝牙/路由：
  - `user/src/device/bt/a2dp_pump.c`：静音保活判断改查路由层
  - `user/src/device/bt/btstack_avdtp_source.c/.h`：USB 状态判断改路由层；USB 回调按活动源门控；新增 `a2dp_source_push_pcm_s16()`、`usbpods_source_stream_start()`
  - `codec_sbc.c`、`codec_aac.c`、`codec_aaceld.c`、`codec_ldac.c`、`codec_lhdc.c`：目标格式请求改走路由层；同步 v1.0.10 包队列（LDAC/LHDC 100 包）
  - `codec_pkt_pool.c/.h`、`bt_core_mode.c`：同步 v1.0.10 池大小/注释
- 控制台：
  - `console.c`、`console_internal.h`、`console_util.c`、`CMakeLists.txt`：注册 `console_cmd_media` 和帮助文本
- 工具/文档：
  - `user/tools/tests/test_host_tools.py`、`usbpods_webui/*`：同步 v1.0.10
  - `user/docs/layout.md`、`review.md`、`roadmap.md`、`testing/headsets.md`：同步 v1.0.10
  - `README.md`、`user/docs/porting-notes.md`：更新当前进度和同步说明

## 6. 里程碑与当前验证结果

| 里程碑 | 内容 | 验证状态 |
|---|---|---|
| M0 基线导入/板级启动 | 导入 v1.0.9 工程；LED 改 GPIO19/-1；FUSB/HUSB 保持 | 构建通过（基线 `0x165140`，静态 DRAM 69,660 B，与 v1.0.9 一致）；已上板：FUSB 日志/烧录、HUSB 枚举、WS2812、蓝牙栈启动正常 |
| M0b AAC 共享适配 | FDK-AAC 编码器+解码器编译；独立解码 handle/锁 | 两个仓库当时均构建通过；当前 usbpods v1.0.10 已不包含该适配，仅 media 保留；实际 AAC 解码运行未上板验证 |
| M1 外设 bring-up | SD/I2S0/I2S1/UART1/编码器驱动和控制台命令 | 部分上板：`i2s out fmt/tone/stop` OK；`i2s in fmt/read/stop` 可运行（无外部源时为 0）；`i2s loop` 可运行但无回环线，数据为浮动；`uart1 send` 返回 5 字节；`enc` ready；`sd mount` 返回 `ESP_ERR_TIMEOUT (263)`（可能未插卡），需插卡复测；UART/I2S 回环、编码器旋转点击未做硬件验证 |
| M2 路由抽象 | 引入 `audio_route`，蓝牙层/USB 解耦 | 构建通过；已烧录启动；`status` 等控制台命令正常；蓝牙耳机未连接（`connected=0`），USB→蓝牙完整播放回归未做；最新固件因运行中的 WebUI 占用产品串口，未做控制台复测 |
| M4-AAC | SD 读取 ADTS `.aac` → FDK 解码 → I2S1 + 蓝牙 slot 池；`media_task`/`aac play/stop/stat` | 代码完成、构建通过、主机侧 15 项单测通过；**未上板验证**：需要插卡、放入 `.aac` 文件并执行 `sd mount`/`aac play` |
| v1.0.10 队列同步 | LDAC/LHDC 各 100 包、共享池 91,136 B、测试/WebUI/文档 | 已同步；构建通过；主机侧 15 项单测通过 |

### 当前构建数据

- 最新镜像：`build/usbpods_s31.bin` = `0x2083a0`（2,130,848 B）
- `factory` 分区 4 MB，剩余 `0x1f7c60`（约 49%）
- 静态 DIRAM：`.bss` 55,792 B、`.data` 17,056 B；DIRAM 总计 198,244 / 503,744 B（剩余约 305,500 B）
- 说明：镜像相比 v1.0.9 增加，主要来自新增的 SD/FATFS、I2S、UART、PCNT 驱动以及 FDK-AAC 解码器代码

## 7. 控制台命令

产品口 HUSB（CDC，`cafe:7015`）控制台支持：

- `media` / `mediastat`：查看外设状态
- `aac play <file>` / `aac stop` / `aac stat`：播放/停止/查看 ADTS `.aac`
- `sd` / `sd mount` / `sd umount` / `sd ls [dir]` / `sd cat <file> [bytes]` / `sd write <file> <text>`
- `i2s in [stat|role master|slave|fmt <rate> <16|24>|read|stop]`
- `i2s out [stat|fmt <rate> <16|24>|vol <0-100>|tone <hz> <ms>|stop]`
- `i2s loop <rate> <16|24> <ms>`（I2S1 TX 回环到 I2S0 RX，需要外部接线）
- `uart1 [init [baud]|send <text>|read [ms]|test <text>]`
- `enc [reset]`

构建/烧录：

```sh
. user/tools/env/env_idf.sh
idf.py build
idf.py -p /dev/serial/by-id/usb-Espressif_USB_JTAG_serial_debug_unit_*-if00 flash
```

## 8. 尚未完成的工作

| 项目 | 当前情况 |
|---|---|
| M3 USB→有线输出路由 | 未实现；`audio_route_sink_select()` 目前只接受蓝牙 sink，USB 输入还不能送到 I2S1 |
| 蓝牙/有线切换 | 未实现 |
| SD 的 WAV / FLAC / MP3 解码 | 未实现；目前只有 ADTS `.aac` 播放路径 |
| `.m4a` 容器 | 第 13 节已实现 MP4/M4A AAC（ALAC 不支持） |
| 外部 I2S0 输入路由 | 驱动已有，尚未接到路由层/蓝牙/有线输出，也未做采样率转换 |
| 旋钮编码器交互 | 只有计数/按键读取，尚未映射音量/切源/切输出/播放控制 |
| LED 状态指示 | 仍是原 USBPods 彩虹渐变，未区分当前音源/输出/播放状态 |
| SD/I2S/UART 硬件验收 | SD 挂载超时待插卡确认；I2S 回环、UART 回环、编码器旋转/按键待接线验证 |
| AAC 上板验证 | 未执行；需要 SD 卡上的 `.aac` 文件和输出验证 |
| USB→蓝牙回归 | v1.0.10 队列改动与 M2 路由抽象后尚未连接耳机/主机音频做完整回归 |
| 内存压力测试 | AAC 解码 + LHDC/AAC 编码并发时的内部 RAM、slot arena 分配未实测 |
| 两仓库提交整理 | media 仓库改动尚未 commit；AAC 解码适配是否同步回 usbpods 尚未决定 |

## 9. 建议的下一步顺序

1. 插入 SD 卡复测 `sd mount`、`sd ls`；放入 ADTS `.aac` 文件测试 `aac play/stat`，验证 I2S1 输出和蓝牙 A2DP 输出
2. 接 I2S1→I2S0 回环线、UART1 TX→RX 回环线、旋钮编码器，完成 M1 硬件验收
3. 连接蓝牙耳机和 USB 主机音源，回归 USB→蓝牙并检查 `push_drops`/`send_fails`/CPU1 占用
4. 实现 M3：USB→I2S1 有线输出 + UART1 状态/控制、蓝牙/有线切换
5. 实现 WAV → FLAC → MP3 解码，复用 `media_task` 和 `audio_route`
6. 实现外部 I2S 输入路由与采样率匹配
7. 实现编码器控制映射和状态灯指示
8. 决定是否把 AAC 解码适配同步回 `usbpods_s31`，并整理提交


## 10. 2026-12-18 追加：WebUI 媒体/外设页与零接线测试

### 新增固件能力

- `i2s_in`：增加累计读取帧数 `frames`；96/88.2k 改用音频 APLL 时钟（并降低 mclk 倍数），修复 96k/24 报 `sample rate is too large`
- `i2s_out`：增加累计写入字节数 `bytes`
- `uart_ext`：增加波特率/累计 TX/RX 字节计数，支持运行时切换波特率
- `console_cmd_media`：
  - `sd ls` 输出 `SD_ENT type=F|D size=N path=...`，`SD_LS count=... path=...`
  - `sd cat <path> <offset> <length>`（支持引号路径），输出 `SD_CAT offset=... n=... size=... path=...` 与 `SD_HEX off=...: ...`
  - `i2s in stat` 增加 `frames=`；`i2s out stat` 增加 `bytes=`；`uart1 stat` 增加 `baud/tx_bytes/rx_bytes`
  - 新增 `i2s in start <rate> <bits> <master|slave>`，每次启动重建 RX 通道（避免 slave 在线重配失败）

### WebUI 新增「媒体 / Media」页

文件：`user/tools/usbpods_webui/usbpods_webui.py`、`index.html`（协议解析、HTTP 动作和前端页面）

- SD 卡：挂载/卸载/刷新、路径输入、目录列表（类型/大小/路径）、上一级；文件分段读取（默认 256 B，偏移可调），显示文本预览与十六进制；`.aac` 文件可触发播放/停止
- 外部 I2S：显示 I2S0 输入状态（运行、采样率、位深、角色、字节、帧数、最近一次读取的帧数/峰值/样本），支持选择 slave/master 与 8–192 kHz、16/24-bit、启动/停止/读取一次；显示 I2S1 输出状态（运行、采样率、位深、软件音量、字节数），支持启动、设音量、1 kHz 测试音、停止
- UART1：显示就绪/波特率/TX/RX 字节数；支持设置波特率、发送文本、读取一次并显示十六进制/ASCII
- 后端轮询 `media/sd/i2s in stat/i2s out stat/uart1 stat/aac stat/enc`，动作后 0.2–0.6 s 补一次状态刷新；`--demo` 模式也能展示模拟 SD 文件和 I2S/UART 状态
- 新增动作：`sd_mount/sd_umount/sd_ls/sd_read/aac_play/aac_stop/i2s_in_start/i2s_in_stop/i2s_in_read/i2s_out_start/i2s_out_stop/i2s_out_vol/i2s_out_tone/uart1_init/uart1_send/uart1_read/media_refresh`

### 零接线实测结果（WT9932S31-TINY，HUSB+HUSB 仅接电脑）

| 项目 | 结果 |
|---|---|
| WebUI → 设备串口连接 | 通过 |
| WebUI 媒体页 HTML/JS（node --check） | 通过 |
| 主机侧单测 `test_host_tools.py`（15 项） | 通过 |
| 媒体状态轮询（MEDIA/SD/I2S_IN/I2S_OUT/UART1/AAC/ENC） | 通过 |
| SD 挂载 | `ESP_ERR_TIMEOUT (263)`（疑似未插卡/接触，需插卡复测）；未挂载时 `sd ls` 返回 `ERR sd not mounted` |
| I2S1 输出 48k/16 测试音 100 ms | 通过，状态 running=1、bytes=48000、stop 后 running=0 |
| I2S1 输出 96k/24 测试音 50 ms | 通过（APLL 生效），状态 running=1、bytes=28800 |
| I2S0 输入 slave 48k/16 启停 | 通过（无外部时钟时读取 0 帧，符合无接线） |
| I2S0 输入 master 96k/24 启停/读取 | 通过，单次读取 64 帧（DIN 悬空） |
| UART1 115200 发送/读取 | 通过，TX=11 B，RX=0 B（未接外部设备） |
| AAC 播放不存在文件错误路径 | 通过，errors=1、playing=0 |
| WebUI `--demo` 模式 SD 列表/读取、I2S/UART/AAC 状态 | 通过 |
| SD 实卡列目录/读文件/AAC 播放 | 待插卡后通过 WebUI 媒体页验证 |

- 最新固件已通过 FUSB 烧录；媒体 WebUI 已在本机 `http://127.0.0.1:8765/` 启动（使用 media 仓库版本）
- 旧 usbpods 仓库的 WebUI 进程占用产品串口，已停止并替换为 media 版本
- 构建结果：最新 `build/usbpods_s31.bin` 约 2.1 MB，具体以 `idf.py size` 为准；主机侧 15 项单测通过


## 11. 采样率与输出策略决定（2026-12-18）

- 有线输出 I2S1：最高 192k/24-bit（当前固件/WebUI 已放开 88.2/176.4/192k 选项，待外部 DAC 实测）
- 蓝牙输出：最高 96k/24-bit（LDAC/LHDC）；SBC/AAC/AAC-ELD 走 48k/16-bit
- 外部 I2S0 输入：通过 UART1 与外部设备通信协调采样率/格式，最高 192k/24-bit
- SD 卡本地播放：源文件采样率不可改，只能向下重采样适配输出上限，不做向上采样
- 本地格式：AAC（ADTS `.aac` 与 `.m4a` 的 AAC 音轨，见第 13 节）、WAV、MP3、FLAC（24/192 FLAC 仅走有线输出）


## 12. SD 全格式播放、24-bit 蓝牙推送与外部 I2S 路由（2026-12-18）

- **解码器**：引入 dr_libs（dr_wav/dr_flac/dr_mp3，Public Domain/MIT-0，见 `LICENSES/dr_libs.txt`），新增 `media_decoder.[ch]`；AAC 仍用 FDK ADTS；统一输出左对齐 S32 PCM，再按目标输出 S16/打包 S24。支持 WAV/FLAC/MP3/AAC(ADTS)；`.m4a` 已在第 13 节实现。
- **媒体播放器**：`aac_player.[ch]` 替换为 `media_player.[ch]`；有线 I2S1 按源采样率/位深输出（16/24-bit，最高 192k；FLAC/WAV 24/192 直通），蓝牙通过 `a2dp_source_push_pcm()` 按当前 codec 目标重采样/降位深（最高 96k/24；新增 `a2dp_source_push_pcm_s24()` 与 24-bit 重采样路径）。源采样率 >192k 时拒绝播放。
- **外部 I2S0 输入路由**：新增 `i2s_input_route.[ch]` 与 CPU0 `i2s_input_task`；I2S0 RX 同时送 I2S1 有线输出和蓝牙 A2DP；新增 `audio_route_bt_push_pcm()`/`audio_route_i2s_*()` 状态门控，避免与 SD 播放抢音源。
- **UART1 协调协议**：`SET I2S RATE <hz> BITS <16|24> ROLE <master|slave>\n`，外部设备回 `OK` 或 `ERR ...\n`；控制台 `i2s in sync <rate> <16|24> <master|slave> [timeout_ms]`，WebUI 增加“UART 协商并启动”按钮并显示 `I2S_SYNC` 结果；无外部设备时返回 `timeout`。
- **WebUI**：媒体页支持 `.aac/.wav/.flac/.mp3` 播放、播放器状态（格式、源/输出采样率与位深、帧数、错误、BT 帧数），I2S 输入显示实时路由帧数/错误及 UART 协商结果。
- **构建/验证**：`idf.py build` 通过；镜像约 2.13 MiB；主机 15 项单测通过；WEBUI JS `node --check` 通过；主机侧用 ffmpeg 生成的 48k/16 WAV、96k/24 FLAC、192k/24 FLAC、44.1k MP3 验证 `media_decoder` 解码帧数/采样率/峰值正确（24-bit FLAC 正确识别为 24-bit）；上板验证：串口连接、`player`/播放缺失文件错误路径、`i2s in sync` 无设备超时路径、192k/24 输出测试音正常（实卡文件播放待插卡）。


## 13. 媒体页独占路由、格式策略与 M4A 支持（2026-12-18）

- **独占路由**：`audio_route` 增加 `generation`、有线目标格式（`wired_req_rate/bits`，0=跟随输入）、`audio_route_resolve_wired_format()`（有线只降不升，目标高于输入返回无效并静音提示）、`audio_route_bt_rate_allowed()`（蓝牙仅允许等于/降采样，额外允许 44.1k→48k）。新增控制台 `route stat|src usb|i2s|sd|sink bt|wired|fmt <auto|rate> <auto|16|24>`；`ROUTE` 行包含输入/输出 kHz/bit、请求/有效有线格式、BT/有线策略、USB→有线统计。切源/切输出先停止/释放旧的 producer 再切换，不再同时写蓝牙和有线。
- **源任务 sink 独占**：`media_player` 按 sink 只推蓝牙或只写 I2S1；蓝牙被策略拒绝时保持节拍并静音；播放结束保持所选 SD 输入（不自动切回 USB）。`i2s_input_route` 同样按 sink 二选一。新增 `pcm_resample.[ch]` 有状态 Q16 立体声重采样/位深转换（S16/S24，24→16 降位深、16→24 填充）。
- **UAC2→有线 I2S1**：新增 `usb_wired_route.[ch]`；USB ISR 只在 source==USB && sink==WIRED 时有界拷贝入 SPSC 环（不依赖蓝牙 codec/streaming，不重采样）；CPU0 `i2s_input_task` 轮询取环、重采样/转换并写 I2S1；USB 停流/切换时清环停输出；统计 out/drop/underrun/errors。USB→蓝牙回调加入 BT 采样率策略检查。
- **调度与修复（内存优化）**：SD 播放块 240 帧 + 绝对时间节拍（避免 FDK/解码耗时叠加导致慢放）；FDK-AAC CCE 分支的大临时结构（CWorkBufferCore1/commonData/channel info）从栈改为堆/复用 WorkBufferCore1，`CAacDecoder_DecodeFrame` 栈帧从约 35 KiB 降到约 592 B；media 任务栈改为 PSRAM 静态栈（24 KiB，`CONFIG_SPIRAM_ALLOW_STACK_EXTERNAL_MEMORY`），不再占用内部 RAM；FDK 解码器经 `FDK_setPsramAlloc()` 将分配定向到 PSRAM（编码器 CPU1 仍用内部 RAM）；USB→有线环形缓冲 2048→1024 帧（12→6 KiB 内部）。FDK 修改以 override 文件保存在 `user/components/fdk-aac/overrides/`（子模块保持上游 v2.0.3 干净）。实测 BT 连接后内部 SRAM free≈154 KiB / largest≈84–90 KiB；AAC/M4A 播放期间 free≈150 KiB / largest≈84 KiB（优化前连接状态约 93 KiB / 31 KiB，播放时约 67 KiB / 31 KiB）。媒体页进一步改为单列纵向顺序（路由卡片 → 蓝牙编码面板 → UAC2 → I2S+UART → SD → 有线 I2S，无分栏）。
- **M4A/MP4 AAC**：新增 `media_m4a.[ch]` 最小 ISO BMFF 解复用（`moov`/`trak`/`hdlr soun`/`mp4a`/`esds` AudioSpecificConfig，`stsz/stsc/stco/co64` 按 chunk 迭代；拒绝 fragmented/ALAC/加密等）；`aac_decoder_open_raw()` 用 `TT_MP4_RAW` + `aacDecoder_ConfigRaw()`；`media_decoder` 新增 `MEDIA_FMT_M4A` 与 `.m4a` 扩展名，使用 FDK raw 模式按 access unit 解码。`test-audio-aac-256kbps.m4a` 已上板验证播放、蓝牙 tx≈33-34 包/s、drops=0。
- **WebUI**：顶栏 `.appbar` 改为 sticky 常驻；详细参数合并为「概览 / 诊断 / 媒体」三页，原「编码设置」页（蓝牙编码开关、LDAC/LHDC 参数、主机/发射格式、当前连接）整体移入媒体页的「蓝牙编码与格式」折叠面板，底部「设备管理」组移除；删除独立“蓝牙 A2DP 输出”卡片及 UAC2 独立面板（UAC2 只保留在总控输入选择与格式摘要中）；顶部紧凑“媒体路由”总控为左输入（UAC2/I2S+UART/SD）、右输出（蓝牙 A2DP/有线 I2S），显示输入/输出 kHz/bit、策略告警、降采样/位深转换提示；其余媒体内容按单列纵向排列（蓝牙编码 → I2S+UART → SD → 有线 I2S），其中蓝牙编码面板内部为两栏（左：编码与格式；右：当前连接 + 发射与主机，不改变文字大小），4 个面板（codec/i2s_uart/sd/wired）均有手动收起/展开按钮，默认全展开，折叠状态存 `localStorage["usbpods.media.collapsed.v1"]`；整体压缩内边距、表单/按钮/编码行高度，提高信息密度但不减信息；修复 pro tab 恢复白名单（旧 `codec` 自动落到 `media`）；播放按钮支持 `.m4a`。
- **验证**：上板验证 SD FLAC 24/96、WAV 16/44、MP3、M4A 44.1 播放；SD→BT 96k→48k 降采样、44.1k→48k 例外、24→16/16→24；SD→有线 96k/24 直通、48k/16 降采样、44.1k 16→24 填充、目标高于输入（192k/24、48k/16）拒绝静音；USB→有线 48k/16 直通、16k/16 降采样、96k/24 目标拒绝；I2S 输入切源/切 sink 状态；主机 20 项单测与 JS 语法检查通过。


## 14. AAC-ELD SD 播放断音修复与引脚连续分组（2026-12-18，历史记录；最终硬件见 pinout.xlsx）

- **AAC-ELD 断音定位**：SD 播放（M4A/FLAC 等）以 240 帧整块推 BT 时，480 样本 slot 的提交间隔在 5–11 ms 抖动；AAC-ELD 编码批处理因此偶发只凑到 1–2 个 AU、25 ms 超时提前发包，发生 2AU 包/30–44 ms 包间隔，耳机端表现为断音/锯齿停顿。硬件 ASRC 任务（CPU1 优先级 8）还会抢占 AAC-ELD 编码任务（优先级 6）。
- **修复**：
  - SD/I2S 非 USB 路径的 16-bit 重采样改走 CPU0 软件线性重采样（USB ISR 路径仍走硬件 ASRC/线性），消除 ASRC 任务对 CPU1 的抢占；
  - media_player BT 输出按约 1 ms 源帧切片推送并节拍等待（与 USB PCM 到达节奏一致）；
  - BT 输出节拍增加约 25 ms 预填提前量（仅蓝牙 sink），吸收 SD 读取/解码抖动；
  - AAC-ELD 编码批处理超时 25→60 ms，不再因 25 ms 抖动提前发 2AU 包；编码任务优先级 6→8；保持 3 AU/包。
  - 验证：M4A/96k FLAC 长播统计 p2(AU 包) 由 1–16/100 降到 0/100，`push_drops=0`、`send_fails=0`，文件 30s 完整播完。
- **引脚分组（历史记录，已废弃）**：该阶段曾按单板集成、三路 I2C、CS43131、连续 GPIO46–57 等过渡方案规划；**已被 2026-12-22 最终双板方案取代**。最终引脚见 [user/docs/pinout.xlsx](pinout.xlsx) 与本文第 3.1 节：上下两块 PCB + 两颗 36P BTB（BTB-T 上边 / BTB-L 左边）、模组顺时针旋转90°、无上板 IO 扩展、ES8389、GPIO55/56/57=AMOLED_EN/TOUCH_RST/SD_CD、GPIO58–61 暂不使用。

## 15. LDAC 内部 RAM 优化与 LHDC 可选编译（2026-12-19）

- **问题定位**：LDAC 连接时 WebUI 的「内部 RAM 余量」（最大连续块）只剩 36 KiB；实测 `sram_free=113,575`、`sram_largest=36,864`、`sram_heap_total=378,655`、`sram_static=82,224`。主要原因是 LDAC PCM slot arena 使用 96 个 128-sample/24-bit slot（`96×128×2×3 = 73,728 B` 内部 heap），而流运行时只需约 2–3 个 ready slot。LHDC 的 Rust 热路径另有约 24.6 KiB 常驻 IRAM（`.iram1.lhdc`）。
- **LDAC slot 收缩**：`AUDIO_SLOT_COUNT_LDAC` 96→32（24,576 B；96k 下约 43 ms、48k 下约 85 ms 缓冲，与 SBC/AAC 同级），`SLOT_MAX_COUNT` 96→48（`SLOT_ARENA_MAX_BYTES` 仍保留 80 KiB 供 LHDC 96k 24×480×6B=69,120 B）。实测 LDAC 48k/24 连接空闲：`sram_free=166,371`、`sram_largest=100,352`、`slot_arena=24,576`；播放 96k/24 WAV→LDAC 48k/24：`push_drops=0`、`send_fails=0`、`slot_ready=0–1`、无解码错误。
- **LHDC 编译开关**：新增 `CONFIG_USBPODS_ENABLE_LHDC`（`main/Kconfig.projbuild` → `USBPods Features`，**默认 n**）。切换无需修改源码：`idf.py menuconfig` 勾选/取消，或在 git-ignored 的 `sdkconfig.defaults.local` 写 `CONFIG_USBPODS_ENABLE_LHDC=y` 后重新构建。
  - 关闭时：`user/components/lhdc/CMakeLists.txt` 不注册源码、不构建 Rust `liblhdcv5.a`；`user/src/device/CMakeLists.txt` 排除 `codec_lhdc.c`、改链接 `codec_lhdc_stub.c`，且不定义 `HAVE_LHDC`；console 命令 `lhdc ...` / `slotcfg ... lhdc*` / `codec lhdc on|off` 返回 `ERR lhdc disabled in build`；固件 `status:` 上报 `lhdc_avail=0`，`SLOT caps` / `SLOTCFG codecs` 过滤掉 LHDC；WebUI/TUI 根据 `features.lhdc=false` 自动隐藏 LHDC 行与格式项（旧固件无该字段时保持兼容显示）。
  - 开启时：恢复编译 Rust LHDC + `codec_lhdc.c`，`status:` 报 `lhdc_avail=1`，WebUI/TUI 恢复 LHDC 控制；两种配置均已完整构建通过。
  - 资源对比（同源码、同优化选项）：关闭 LHDC 后 `.iram0.text` 125,090→100,454 B（−24,636 B），`.dram0.data` 17,144→15,376 B，`.dram0.bss` 64,920→63,544 B（静态内部 RAM 共 −27,780 B），`.flash.text`+`.flash.rodata` 共 −56,230 B，固件 bin 大小 0x2253f0→0x211110（−82,656 B，约 −80.7 KiB）。
- **最终验证（LDAC slot 收缩 + LHDC 关闭）**：烧录后 LDAC 自动重连；空闲 `sram_free=194,335` / `sram_largest=129,024` / `sram_min=162,224` / `slot_arena=24,576` / `sram_heap_total=406,655`；播放 96k/24 WAV→LDAC 48k/24 期间 `sram_free≈192,363` / `sram_largest=126,976`、`push_drops=0`、`send_fails=0`、`player` 帧计数连续无错误；WebUI `features.lhdc=false`、`cfg.codecs=LDAC,AAC-ELD,AAC,SBC`。主机测试 21 项 + `test_media_core.py` 2 项通过，WebUI `node --check` / Python `py_compile` 通过。

## 16. SD 卡播放卡顿修复：媒体文件 16 KiB 缓冲 IO（2026-12-19）

- **现象**：SD 卡音乐（WAV/FLAC 等）播放持续顿卡，日志无错误；96k/24 WAV→LDAC 96k/24 实测媒体任务占 CPU0 70–95%，BT `tx_pkts` 从 188/s 降到 133–140/s，甚至偶发 A2DP 槽位积压但 `push_drops` 维持 0（数据被无声拖慢/断续）。
- **定位**：临时在 `media_player` 循环打点（验证后已移除）显示每次读取 240 帧 WAV 平均耗时 **3,187 µs**，而 96k 下每块实时预算只有 2,500 µs；`media_decoder` 走 picolibc 默认 stdio 缓冲，而本工具链 `BUFSIZ=128` 字节，一次 1440 B 的 `fread` 被拆成大量 VFS→FatFS→SD 单扇区事务（每扇区约 1 ms，且反复 malloc/DMA bounce）；M4A 还按每个 AAC frame 做 `fseek+fread`。
- **修复**：
  - 新增 `user/src/device/audio/media_io.[ch]`：为每个 SD 媒体文件 `fopen` 后配置 **16 KiB** 内部 DMA 对齐 stdio 缓冲（`heap_caps_aligned_alloc(4, 16384, INTERNAL|DMA|8BIT)`，失败回退内部/PSRAM 对齐缓冲），用 `setvbuf(..., _IOFBF, ...)`；提供统一的 `media_io_open/read/seek/tell/close`。
  - `media_decoder.c`：WAV/FLAC/MP3 改用 dr_libs 的自定义回调接入 `media_io`（不再用默认 `drwav_init_file`/`drflac_open_file`/`drmp3_init_file`），ADTS AAC 改用 `media_io_read`。
  - `media_m4a.c`：改用 `media_io`，并在 `media_m4a_read_frame` 中比较 `media_io_tell` 与 `cur_offset`，连续样本不再每帧 `fseek`，让 16 KiB 缓冲顺序命中。
  - `media_io.c` 已加入 `device` 组件 GLOB；新增文件后本地开发需 `idf.py reconfigure`。
- **验证**：96k/24 WAV → LDAC 96k/24 完整 30 s 播放（2,880,000 帧）：媒体任务读取均值 **399 µs/块**（原 3,187 µs），CPU0 降到 19–37%，BT `tx_pkts` 稳定 187–188/s，`push_drops=0`、`send_fails=0`，trace 无 `SLOT_DROP`/`SEND_FAIL`；96k FLAC CPU0 27%，无错误；44.1k WAV/FLAC/MP3/M4A → 有线 I2S1 全部 `errors=0`/`i2s_err=0`，30 s M4A 完整播放（30.07 s 音频）；16 KiB 缓冲分配期间 `sram_largest=110,592 B`（播放结束释放回 129,024 B），仍远高于 65 KiB。主机测试 23 项（含 M4A/媒体核心 C 测试）通过。
