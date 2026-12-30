# 移植与当前状态

## 当前实现

- 基于 `usbpods_s31` v1.0.9 导入 ESP-IDF 工程；共享队列同步 v1.0.10。
- 输入：SD（WAV/FLAC/MP3/ADTS AAC/M4A AAC）、外部 I2S0+UART1、USB UAC2；FatFs API 使用 UTF-8，支持中文/Unicode 长文件名显示与播放。
- 输出：蓝牙 A2DP（SBC/AAC/AAC-ELD/LDAC，LHDC 可选编译默认关闭）、有线 I2S1（最高 192k/24）。
- 独占路由：`route src usb|i2s|sd`、`route sink bt|wired`、`route fmt <auto|rate> <auto|16|24>`、`route stat`；有线只降不升，蓝牙仅 44.1k→48k 例外；位深 24→16 降低、16→24 填充。未选中的 UAC2 输入在 FIFO 直接丢弃；未选中的蓝牙输出停止供数/编码并清空 slot；SD/I2S 未播放时不生成蓝牙静音；SD 媒体任务优先级高于 USB 任务，避免 192k/24 解码被 UAC2 后台流打断。
- 已修复：SD 16KiB 媒体缓冲、96k/24 FLAC 周期杂音、AAC-ELD 断音；LDAC slot 缩到 32 槽，LHDC 默认关闭，CPU0 负责 SD 解码、CPU1 负责音频输出/蓝牙。
- WebUI：概览/诊断/媒体三页；媒体路由、蓝牙编码、I2S+UART、SD 浏览、有线 I2S、手动折叠/localStorage、重连按钮。
- HUSB 复合增加 USB MSC：microSD 映射为可读写 U 盘（接口5，EP 0x02 OUT/0x87 IN，60KiB PSRAM 缓冲）；独立工作线程 + bounce buffer 异步执行 SD 原始扇区读写，回调不阻塞在 SD 锁上；SD 使用 40MHz High Speed（不支持时自动回退 20MHz），开机在 USB 任务创建后异步挂载并支持主机 TUR 触发的挂载重试。与媒体播放/控制台共用 SD 互斥锁；主机 MSC 活跃时禁止设备侧 `sd write`。Linux 主机已验证挂载、16/32MiB 读写 SHA-256 校验、并发播放与 `sd umount` 后自动重挂；60KiB 缓冲下实测写约 4.6MB/s、读约 6.9MB/s（SD 卡写速为当前主要瓶颈）。Windows/macOS 暂未适配验证。
- 内部 RAM 优化：TinyUSB class 缓冲（MSC 60KiB + CDC/HID/Audio 约 62KiB）经 `EXT_RAM_BSS_ATTR` 放 PSRAM；USB MSC bounce buffer 60KiB 与 worker 栈、媒体 16KiB stdio 缓冲、USB/外部 I2S 有线路由缓冲、PCM slot arena、硬件 ASRC ring、HCI 接收缓冲、蓝牙 SDP/扫描缓存、控制台测试缓冲、`status_led`/`usb_msc` 栈均迁 PSRAM（带内部回退）；5 个编码任务共用单块 16KiB 内部 RAM 栈（实时任务不迁 PSRAM）；`console`/`settings` 栈因 NVS/Flash 写入关闭 cache 的约束保留内部。实测内部空闲堆约 236KiB、最大连续块约 164KiB。NVS 写入并发已实测。
- 主机测试：28 项通过；WebUI JS 语法检查通过。

## 最终主控板引脚（定稿）

完整表见 [pinout.xlsx](pinout.xlsx)，说明见 [companion-board-plan.md](companion-board-plan.md)。

- 显示：RM690B0 QSPI；RESX=GPIO8，D3=GPIO9，CSX=GPIO10，D0=GPIO11，SCLK=GPIO12，D1=GPIO13，D2=GPIO14，TE=GPIO4，AMOLED_EN=GPIO3；面板 pin18/19/23/24→GPIO11/13/14/9，pin25/26 NC。
- 触摸：TOUCH_RST=GPIO2，TOUCH_INT=GPIO5；UPIIC（GPIO6/7）=ES8389+RDA5807M+触摸。
- 音频：I2S1=GPIO15–19（ES8389+模拟麦）；RTCIIC（GPIO48/47，4.7k 上拉 3V3）=RTC+QMI8658A。
- 存储：SDIO=GPIO20–25，SD_CD=GPIO1。
- 外部接口：SH1.0-10P（2×+5V 输入/2×GND）；I2S0=GPIO49–52，UART1=GPIO53/54。
- USB：USB1 FS=FUSB（GPIO33/34，USB Serial/JTAG）；USB2 HS=HUSB（模组 pin33/34）。
- 其他：BQ24075RGTR（PGD=GPIO45、CHG=GPIO44、BAT_ADC=GPIO42）；WAKEPIN=GPIO0；编码器 ENCB/ENCS/ENCA=GPIO55/56/57；WS2812=GPIO43；GPIO36/37/60/61 strap；GPIO35/38/39/40/46/58/59 NC；GPIO26–32/41 保留；pin63 ANT 净空。
- 统计：62 GPIO = 43 已分配 + 11 空闲/strap/NC + 8 保留/NC。

## 代码引脚同步状态

- 最终主控板引脚已同步到：`user/src/bsp/board_pins.h`（代码侧统一引脚表）、
  `main/Kconfig.projbuild`、`sdkconfig.defaults.esp32s31` 以及各驱动默认值。
- 已接入驱动的引脚：LEDD/WS2812=GPIO43；I2S0=GPIO49–52；I2S1=GPIO15–19
  （TX 使用 15–18，DIN=19 预留）；UART1=GPIO53/54；编码器 ENCA/ENCB/ENCS=57/55/56；
  SDIO=GPIO20–25 + SD_CD=GPIO1；I2C=UPIIC（GPIO6/7）与 RTCIIC（GPIO48/47）。
- 尚未接入驱动的最终板引脚（RM690B0 QSPI、触摸、AMOLED_EN、LCD_TE、BQ24075、
  WAKEPIN 等）固定在 `board_pins.h` 中，主控板对应驱动接入时直接引用。
- `i2c_buses` 已从旧三路测试总线（16/17/18、46/47/48、2/3/4）重构为最终板两路
  UPIIC/RTCIIC；控制台 `i2c` 命令支持 `scan [0|1|all]`。
- 旧开发板测试引脚默认值已移除（LED=19、I2S1=43/44/45/MCLK35、UART=52/53、
  编码器=38/39/40 等不再出现在代码默认配置中）。

## I2C 器件地址与屏幕控制器

- **RTCIIC（GPIO48/47）**：外部 RTC **0x51**；QMI8658A **0x6A**（原理图 ISA0=1；无 ACK 时核对 SA0/ISA0 与手册映射）。
- **UPIIC（GPIO6/7）**：ES8389 **0x13**（7-bit `00100xy`，AD1=1/AD0=1 → `0010011b`，8-bit 写 0x26）；RDA5807M **0x10**（`0010000b`，8-bit 写 0x20）；触摸屏 **0x2C**。
- **屏幕**：驱动控制 **RM690B0 QSPI 4-lane**，450×600 RGB888；无 I2C 地址，使用 QSPI + 控制 GPIO（见 `user/src/bsp/board_pins.h`）。
- 地址集中定义于 `user/src/bsp/board_devices.h`，`i2c_buses` 暴露预期器件表，控制台 `i2c dev` / `i2c` / `i2c scan` 可查看与探测。

## USB 后续规划（已写入文档，尚未实现）

- **USB DFU / DFU Runtime + OTA 复合接口**：在 HUSB `cafe:7015` 中增加 DFU 接口，应用内通过
  控制台/WebUI/按键显式请求后进入，保留 FUSB `303a:1001` ROM 烧录/救砖；需先调整
  `partitions.csv` OTA 分区、启用 TinyUSB DFU 类（`CFG_TUD_DFU`/`CFG_TUD_DFU_RUNTIME`）、
  描述符/回调与镜像校验/回滚。当前未实现，仍是计划项。
- **手柄 Host 方案（后续目标，当前不实现）**：独立掌机/模拟器方向规划为 HUSB HS OTG Host +
  外部 5V/CC 改板；但当前功能板没有 USB Host 所需的 CC DFP/DRP + 5V VBUS 输出电路，本阶段
  不做 Host 端口，HUSB 保持 Device 复合设备（UAC2/CDC/HID/MSC）。后续硬件改板后再实现 USB
  Host/HID Host、Device↔Host 模式切换、2.4G 接收机/手柄输入映射、RM690B0/LVGL 与统一输入层；
  详见 [usb-plan.md](usb-plan.md)。

## 尚未完成

- 编码器交互映射（音量/切源/切输出/播放控制）。
- 外部 I2S0 真实源与 UART1 协议联调。
- 最终主控板外设驱动与界面：RM690B0/LVGL、触摸、ES8389、RDA5807M、RTC、QMI8658A、BQ24075、WS2812/编码器交互。
- 蓝牙/UAC2 全 codec 回归、SD 异常/压力测试。
