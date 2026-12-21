# 移植与开发板验证记录

## 基线来源

- 来源仓库：`usbpods_s31`，初始基线 commit `b03726b`（v1.0.9；tag `v1.0.9` = `354382f`）
- 已同步 `usbpods_s31` v1.0.10（`d1aabe3`）的发送包队列调整：`LDAC_PKT_QUEUE=100`、`LHDC_PKT_QUEUE=100`、`CODEC_PKT_POOL_BYTES=91136`，以及对应注释、测试断言、WebUI 版本与 `user/docs/` 文档；另同步 `43793de` 的 roadmap 待办
- 导入方式：快照导入受版本控制的文件（不含 `build/`、`sdkconfig`、`managed_components/`）
- 子模块固定：`btstack` b390176（`Rh-i/btstack`）、`fdk-aac` 716f439（v2.0.3）、`ldacBT` fbffba4 + 嵌套 `libldac` 82b6a1a
- 媒体仓库保留原 `docs/`，工程入口仍为根目录 `idf.py`

## 媒体仓库独立改动（FDK-AAC 解码器）

### FDK-AAC 解码器适配（M0b）

- `user/components/fdk-aac/CMakeLists.txt`：由仅编译编码器扩展为同时编译 `libAACdec`、`libMpegTPDec`、`libSBRdec`、`libSACdec`、`libDRCdec`；公开 `libAACdec/include`。保持 `-std=gnu++11 -O2 -fno-exceptions -fno-rtti`
- `user/src/device/audio/aac_decoder.[ch]`：ADTS `.aac` 解码适配层，独立 `HANDLE_AACDECODER`，不共用 `handleAAC`/`codec_fdk_lock()`；输出 16-bit 交错立体声（单声道复制、多声道下混到 2 声道）；解码任务在 CPU0，编码任务仍在 CPU1
- 内存策略：按用户决定允许 AAC 占用较多内部 RAM，不强行把 FDK 小块迁到 PSRAM；需在真实 AAC 播放 + LHDC/AAC 编码并发时实测 `sram_free`/`sram_largest` 与 slot arena 分配
- 现状：媒体仓库已构建通过；该 AAC 解码适配当前只保留在 `media_player_s31`（`usbpods_s31` v1.0.10 不包含 `device/audio/aac_decoder.*` 与 FDK decoder 编译改动）。若后续决定同步回 usbpods，需要按独立 `core:` 提交处理
- 上板验证：当前媒体固件尚未执行 AAC 真实文件播放测试；`usbpods_s31` v1.0.10 的共享队列改动需要在媒体固件重新构建后一起验证

### 内部 RAM 与 LHDC 可选编译（2026-12-19）

- LDAC 内部 PCM slot arena 从 96 槽（73,728 B）缩到 32 槽（24,576 B；96k 约 43 ms、48k 约 85 ms 缓冲）。修复前 LDAC 连接时 `sram_largest=36 KiB`（`sram_free=111 KiB`），收缩后 `sram_largest=100 KiB`；叠加 LHDC 关闭后 `sram_largest≈124–129 KiB`、`sram_free≈192–194 KiB`（LDAC 播放 96k/24 WAV 时 `push_drops=0`、`send_fails=0`）。
- LHDC V5 默认不编译：`main/Kconfig.projbuild` 的 `CONFIG_USBPODS_ENABLE_LHDC` 默认 `n`。无需改源码，用 `idf.py menuconfig` → `USBPods Features` 或 `sdkconfig.defaults.local` 中写 `CONFIG_USBPODS_ENABLE_LHDC=y` 即可重新启用；禁用时 `components/lhdc` 不构建 Rust 静态库、device 换成 `codec_lhdc_stub.c`，console 返回 `ERR lhdc disabled in build`，WebUI/TUI 依 `status: lhdc_avail=0` 自动隐藏 LHDC。省约 27 KiB 静态内部 RAM（含 24.6 KiB IRAM）和约 80 KiB 固件体积。
- 运行时按槽位的 `codec lhdc off` 只能关闭 LHDC 协商，不能释放已编译的 IRAM；要省 RAM 必须用上述编译开关。运行时切换只影响下一次连接。

- SD 播放卡顿修复（2026-12-19）：picolibc 默认 `BUFSIZ=128 B` 导致 WAV 240 帧读取平均 3,187 µs（实时预算 2,500 µs），媒体任务 CPU0 70–95%、LDAC 96k 发包由 188/s 掉到 133–140/s。新增 `media_io.[ch]` 为媒体文件配置 16 KiB 内部 DMA 对齐 stdio 缓冲（`setvbuf`），WAV/FLAC/MP3 改 dr_libs 自定义回调、ADTS/M4A 走 `media_io`，M4A 连续样本跳过逐帧 `fseek`。修复后 WAV 读取 399 µs/块，CPU0 19–37%，30 s WAV→LDAC 96k 完整播完，`push_drops=0`/`send_fails=0`；播放期最大连续块 110,592 B（缓冲释放后 129,024 B）。

- 96k/24 FLAC 播放规律杂音修复（2026-12-21）：测试卡上的 96k/24 FLAC 使用 8192 帧 FLAC 块，dr_flac 每次整块解码最大 ~37 ms；原 I2S1 TX DMA 仅 `dma_desc_num=4 × 243 帧`（96k/24 约 10 ms），每个 FLAC 块边界都会欠载，30 s 文件实际播放 33.1 s 并伴随周期杂音（WAV 30.002 s、FLAC 16/44 30.009 s 正常）。`media_player` 有线路径新增 PSRAM 512 KiB `StreamBuffer`（`xStreamBufferCreateWithCaps(..., MALLOC_CAP_SPIRAM)`）和独立 `media_i2s` 写出任务（当前已随音频布局迁移到 CPU1 优先级 4）：解码侧预先填充、按目标格式打包写入环，写出任务按 240 帧实时阻塞写 I2S1；支持格式切换重置、路由/停止快速中止与 EOF 排空。验证：FLAC 24/96 播放 30.011 s、WAV 24/96 30.008 s、FLAC 16/44（输出 24-bit）30.010 s，输出字节数与文件帧数精确一致，停止响应 23 ms；主机 22+2 项测试通过。

- UAC2 独立输入格式与 CPU1 音频布局（2026-12-21）：恢复 UAC2 HS 176.4/192k 支持（`s_supported_rates`、Clock Source 6 档、控制缓冲 96 B、EP 软件缓冲 2448 B；全速模式仍限制 96k）；`audio_route_request_format()` 仅在 UAC2→蓝牙路径接受 codec 请求，切到有线时清除主机格式请求，`usbpods_usb_format_changed()` 也仅在 sink=BT 时触发蓝牙重连对齐，避免蓝牙 codec 把 UAC2→有线主机格式拉回 48k/16；WebUI 将“UAC2 主机输入格式”从蓝牙编码面板移到路由输入区并增加 176.4k/24、192k/24（Windows 走系统声音设置）。双核布局：`media_task`（SD 解码）固定 CPU0；`i2s_input_task`、`media_i2s` 写出任务及蓝牙编码任务固定 CPU1；USB TinyUSB/中断、控制台、设置、状态灯留 CPU0。任务实测：`media` core=0、`i2s_in` core=1；UAC2→有线播放时 CPU0≈5–8%、CPU1≈4–8%。UAC2 HS 枚举范围为 `44100,48000,88200,96000,176400,192000`；WebUI 路由输入区提供主机格式控件，Windows 走系统声音设置。

## 开发板：WT9932S31-TINY

- 模组 WT0132S31-S1，ESP32-S31，16 MB Flash + 32 MB PSRAM
- FUSB J2 = USB Serial/JTAG（烧录/日志）；HUSB J1 = High-Speed USB OTG（UAC2+CDC+HID）
- 副机方案将 FUSB（USB1P1_DN/DP，64-pin 符号 35/36，引脚表 GPIO33/34 焊盘）直接引到独立 USB-C 作 USB Serial/JTAG；删除外置 UART0 + CH343P，GPIO58/59 释放为空闲/测试点；HUSB 仍为模块专用 40/41 产品口；GPIO37 需上拉保持高选 FUSB
- WS2812 IO19；BOOT IO61；SDMMC slot0 IO20–25（4-bit），片上 LDO channel 1 1.8 V
- 本阶段使用的扩展引脚（Kconfig 可改）：
  - I2S0 RX：BCLK IO49 / WS IO50 / DIN IO51（默认 slave，可由控制台/配置改 master）
  - I2S1 TX：当前测试固件 BCLK IO43 / WS IO44 / DOUT IO45 / MCLK IO35（master；均 <47，杜邦线接 CS4344；Rev B 正式规划仍 54/55/56）
  - UART1：TX IO52 / RX IO53（默认 115200 8N1）
  - 编码器：固件默认已改为 MCU GPIO38/39/40 直连（`CONFIG_MEDIA_ENC_A/B/S_GPIO=38/39/40`，A/B=PCNT 正交输入，S=按键），不再走 TCA9555；外接编码器后 `enc` 可读
  - 诊断：新增 `user/src/device/periph/i2c_buses.[ch]` + 控制台 `i2c` 命令（scan/get/set，三路 I2C 懒初始化）；I2S1 新增可选 MCLK `CONFIG_MEDIA_I2S_OUT_MCLK_GPIO=35`（CS4344 测试）
  - 三路 I2C：GTW623 触摸独占 = I2C0 GPIO16/17 + INT18（紧邻 QSPI 屏幕）；TCA9555 独占 = I2C1 GPIO46/47/48；MPU6050 + CS43131 共用 = LP_I2C0 GPIO2/3 + MPU INT4（RTCIO，`LP_I2C_NUM_0`；CS43131 默认 MCU I2C，RST/INT=TCA P13/P14）
  - 副机 QSPI AMOLED（450×600 RGB888，RM690B0）：CSX=GPIO8、SCLK=GPIO9、D0–D3=GPIO10–13（SPI2_HOST GPIO matrix，目标 80 MHz）、RESX=GPIO14、TE=GPIO15、AMOLED_EN=GPIO19（BV6820A）；无背光 PWM；直连 51-pin FPC、不使用转接板，单板尽量不跨板；当前无屏测试固件临时将 I2S1 输出设为 GPIO43/44/45 + MCLK GPIO35（均 <47），Rev B 正式仍为 54/55/56
  - 分组（连续 GPIO46–57）：TCA9555 专用 I2C1 46/47/48（SDA/SCL/INT，16-bit 0x20，P00–P07/P10–P17 全部用满）+ I2S0 输入 49/50/51 + UART1 52/53 + I2S1 54/55/56（I2S1 从机 ↔ CS43131）+ GPIO57 空闲/SWIRE 预留；电池 ADC 在 GPIO42；触摸 I2C0 GPIO16/17/18 靠近 QSPI 屏幕，MPU LP_I2C0 GPIO2/3 + INT4；以上已与 `docs/pinout.html` / `docs/companion-board-plan.md` / `docs/screen-subsystem-schematic.md` 对齐；开发板 GPIO46–57 在 U5（未焊接）/DVP FPC 区域

## 已完成的里程碑

- **M0 基线导入/板级启动**：WS2812 改 GPIO19/-1，FUSB/HUSB 保持；`idf.py build` 通过；基线静态 DRAM 69,660 B、镜像 `0x165140` 与 v1.0.9 一致
- **M0b AAC 共享适配**：两仓库编译含编码+解码的 FDK-AAC 通过
- **M1 外设 bring-up（代码 + 部分上板）**：
  - 新增 `device/storage/sd_card`、`device/audio/i2s_in`、`device/audio/i2s_out`、`device/uart/uart_ext`、`device/input/rotary_encoder`
  - 新增控制台命令 `media/sd/i2s/uart1/enc`
  - 上板日志确认：WS2812 GPIO19、UART1 ready、编码器 PCNT ready、USB UAC2+CDC+HID 枚举、蓝牙栈启动
  - 上板命令确认：`i2s out fmt/tone/stat/stop` OK；`i2s in fmt/read/stop` 可运行；`i2s loop` 可运行（无外部回环线时为浮动数据）；`uart1 send` 返回字节数；`enc` 可读
  - `sd mount` 当前返回 `ESP_ERR_TIMEOUT (263)`（待确认卡是否插入/接触）
  - 带 I2S 模块后镜像 `0x18f840`（约 +168 KiB，来自 FATFS/SD/I2S/UART/PCNT 驱动）；静态 DIRAM `.bss` 55,624 / `.data` 16,792
- **M2 路由钩子**：新增 `device/audio/audio_route.[ch]`；`a2dp_pump.c`、`btstack_avdtp_source.c`、5 个 codec 的 `usb_audio_request_format()` 改为路由层调用；M2 构建通过并已烧录启动，USB→蓝牙行为待带耳机/主机音频回归
- **M4-AAC（构建通过，待上板验证）**：
  - 新增 `user/src/device/audio/aac_player.[ch]`：读取 SD/FATFS 中的 ADTS `.aac` 文件，调用 `aac_decoder` 解码，输出 16-bit 立体声 PCM 到 I2S1（`i2s_out_*`）并通过 `audio_route` 推入蓝牙 A2DP slot 池；支持损坏帧跳过/重同步和统计计数
  - 新增 `user/src/tasks/media_task.c`，在 `app_init()` 中以 CPU0 优先级 3、16 KiB 栈创建；`aac_player_init()` 初始化命令队列
  - `audio_route.[ch]` 接入 SD 源状态与 `audio_route_bt_push_pcm_s16()`；`btstack_avdtp_source.[ch]` 增加 `a2dp_source_push_pcm_s16()` 与 `usbpods_source_stream_start()`，USB PCM 回调按路由源门控
  - 控制台新增 `aac play <file>`、`aac stop`、`aac stat`；`mediastat` 之外单独输出 `AAC ...` 状态行
  - 构建：`idf.py build` 通过（同步 v1.0.10 队列调整后重新构建验证）；主机侧 15 项单测通过；未执行上板验证

## 下一步

- 插卡/接线复测 SD、I2S1→I2S0 回环、UART1 回环、编码器旋转与按键
- 上板验证 M4-AAC：SD 卡放入 ADTS `.aac` 文件，执行 `sd mount`、`aac play <file>`、`aac stat`，检查 I2S1 输出与蓝牙 A2DP 输出、内存与任务栈
- M3 有线输出：USB 源 → I2S1 TX + UART1 状态/控制、BT/有线切换
- M4 其余格式：WAV → FLAC → MP3，复用 `media_task` 与 `audio_route`
- M5 外部 I2S 输入：I2S0 源接入路由与采样率匹配
- 两仓库同步：`usbpods_s31` 已更新到 v1.0.10；本仓库已同步其 LDAC/LHDC 100 包队列（91,136 B PSRAM 池）与文档/测试/WebUI 版本。AAC 解码适配当前仅在本仓库
