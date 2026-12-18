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

## 开发板：WT9932S31-TINY

- 模组 WT0132S31-S1，ESP32-S31，16 MB Flash + 32 MB PSRAM
- FUSB J2 = USB Serial/JTAG（烧录/日志）；HUSB J1 = High-Speed USB OTG（UAC2+CDC+HID）
- WS2812 IO19；BOOT IO61；SDMMC slot0 IO20–25（4-bit），片上 LDO channel 1 1.8 V
- 本阶段使用的扩展引脚（Kconfig 可改）：
  - I2S0 RX：BCLK IO49 / WS IO50 / DIN IO51（默认 slave，可由控制台/配置改 master）
  - I2S1 TX：BCLK IO54 / WS IO55 / DOUT IO56（master）
  - UART1：TX IO52 / RX IO53（默认 115200 8N1）
  - 编码器：当前禁用（Kconfig 引脚 -1）；最终副机走 TCA9555 P05–P07
  - 分组（连续 GPIO46–57）：TCA9555 46/47/48（SDA/SCL/INT）+ I2S0 输入 49/50/51 + UART1 52/53 + I2S1 输出 54/55/56 + 背光 PWM 57；电池 ADC 在 42；以上已与 `docs/pinout.html` / `docs/companion-board-plan.md` 对齐；开发板 GPIO46–57 在 U5（未焊接）/DVP FPC 区域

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
