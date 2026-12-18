# 新产品需求与路由规划（文档阶段）

## 定位

ESP32-S31 多功能音频播放/路由设备：支持本地 SD 卡、外部 I2S 和 USB 音频输入，
支持蓝牙 A2DP 和 I2S/其他耳放有线输出。

## 源 × 输出矩阵

| 输入源 | 蓝牙 A2DP 输出 | I2S / 其他耳放有线输出 |
|---|---|---|
| SD 卡本地播放 | 待实现 | 待实现 |
| 外部 I2S 输入 | 待实现 | 待实现 |
| USB 音频输入 | 待实现 | 待实现 |

已确定的输出/输入约束：

- 有线输出（I2S1 TX）：最高支持 192k/24-bit（DAC/耳放需支持对应采样率）
- 蓝牙输出（A2DP Source）：最高 96k/24-bit（LDAC/LHDC）；SBC/AAC/AAC-ELD 为 48k/16-bit 路径，蓝牙不超过 96k
- 外部 I2S 输入（I2S0 RX）：通过 UART1 与外部源设备通信协调采样率/格式，最高 192k/24-bit
- SD 卡本地文件：源采样率不可改，只能向下采样（downsample）以适配输出/编码上限；不向上采样
- 本地格式支持范围：AAC（ADTS `.aac` 与 MP4/M4A `.m4a` 的 AAC 音轨；ALAC 不支持）、WAV、MP3（最高 48k）、FLAC（可到 24-bit/192k，192k 仅走有线输出）
- 当前固件已实现：`media_decoder`（dr_libs WAV/FLAC/MP3 + FDK-AAC ADTS/M4A raw）与 `media_player`；独占输入（UAC2 / I2S+UART / SD）与独占输出（蓝牙 / 有线 I2S）通过路由层选择；有线按目标只降不升、蓝牙仅允许 44.1k→48k 例外升采样；外部 I2S0 输入通过 UART1 协议 `SET I2S RATE <hz> BITS <16|24> ROLE <master|slave>` 协商格式

## 硬件规划参考

- 方屏副机引脚与供电/烧录方案：见 `companion-board-plan.md`。
- 可交互引脚图：见 `pinout.html`。
- 已规划的硬件接口包括：
  - SDIO slot0：GPIO20–25（SD 卡，D0=20/D1=21/D2=22/D3=23/CLK=24/CMD=25）
  - I2S0：GPIO49/50/51（外部音频输入，最高 192k/24）
  - I2S1：GPIO54/55/56（有线音频输出 BCLK/WS/DOUT；与 TCA/I2S0/UART1 形成连续 GPIO46–57）
  - UART1：GPIO52/53（外部设备通信，可用于耳放控制等）
  - UART0：GPIO58/59 → CH343P（烧录/日志）
  - RGB565 方屏、触摸、TCA9555、PMU 等：见副机方案文档

## 从 USBPods 迁入的显示/LVGL 规划要点

以下内容原位于 USBPods 的 review/roadmap 文档，属于本新产品文档范围：

- 屏幕为 RGB565 并行 IOMUX（无 MIPI DSI）。
- 显存/刷新方案：PSRAM 全帧 RGB565 缓冲；先验证无 bounce 直接 DMA scanout；
  LVGL heap/资源放 PSRAM；CPU0 低优先级局部脏区刷新。
- 若必须 bounce，注意 IDF RGB 驱动 EOF ISR 的 PSRAM→内部 memcpy 带宽，
  以及内部保留块不得挤占音频编码的连续 arena。
- 具体显存/缓冲方案见 `companion-board-plan.md` 第 8 节。

## 迁移来源与边界

- 迁移自 `Rh-i/usbpods_s31` v1.0.9（USB UAC2 声卡 → 蓝牙 A2DP）。
- 原 USBPods 工程只保留 USB 声卡功能；本目录承接新的 SD/I2S/USB 播放与
  I2S/耳放/蓝牙输出产品规划。
- 当前已在 `media_player_s31` 建立固件工程（移植自 USBPods v1.0.9，已同步 v1.0.10 共享队列调整）；当前实现进度和开发板验证见 `porting-status.md`。
