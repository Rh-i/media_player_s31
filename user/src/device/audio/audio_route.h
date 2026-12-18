/**
 * @file audio_route.h
 * @brief 音源/输出路由层（USB/SD/I2S -> 蓝牙/有线）。
 *
 * 同时只有一个活动输入源和一个活动输出 sink；提供采样率/位深策略：
 * 有线输出只降不升（目标高于源时无效），蓝牙仅允许 44.1k→48k 例外升采样。
 */

#ifndef USBPODS_AUDIO_ROUTE_H
#define USBPODS_AUDIO_ROUTE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    AUDIO_ROUTE_SOURCE_USB = 0,
    AUDIO_ROUTE_SOURCE_SD,
    AUDIO_ROUTE_SOURCE_I2S,
} audio_route_source_t;

typedef enum {
    AUDIO_ROUTE_SINK_BT = 0,
    AUDIO_ROUTE_SINK_WIRED,
} audio_route_sink_t;

void audio_route_init(void);

audio_route_source_t audio_route_source(void);
audio_route_sink_t audio_route_sink(void);
bool audio_route_source_select(audio_route_source_t source);
bool audio_route_sink_select(audio_route_sink_t sink);

/** 路由每次切换递增；源任务在写入 sink 前校验以避免旧帧落入新 sink。 */
uint32_t audio_route_generation(void);

/** 是否有线输出目标采样率在标准列表内（8000..192000）。 */
bool audio_route_rate_supported(uint32_t rate_hz);

/**
 * 有线输出目标格式：rate_hz=0 表示跟随输入，bits=0 表示跟随输入；
 * 支持 16/24-bit。合法 rate 为 audio_route_rate_supported() 的值。
 */
bool audio_route_wired_format_set(uint32_t rate_hz, uint8_t bits);
void audio_route_wired_format_get(uint32_t *rate_hz, uint8_t *bits);

/**
 * 解析有线输出实际格式：只降不升。
 * 显式目标 rate > src_rate 返回 false（不静默 clamp），调用方应静音并提示。
 * 位深：24-bit 源可输出 16/24，16-bit 源可输出 16 或按目标填充为 24。
 */
bool audio_route_resolve_wired_format(uint32_t src_rate, uint8_t src_bits,
                                      uint32_t *out_rate, uint8_t *out_bits);

/** 蓝牙采样率策略：允许等于/降采样，仅额外允许 44100→48000。 */
bool audio_route_bt_rate_allowed(uint32_t src_rate, uint32_t dst_rate);

/** SD 播放任务设置当前是否正在输出有效 PCM。 */
void audio_route_sd_set_playing(bool playing);
bool audio_route_sd_is_playing(void);

/** I2S0 输入路由设置当前是否正在输出有效 PCM。 */
void audio_route_i2s_set_playing(bool playing);
bool audio_route_i2s_is_playing(void);

/** 非 USB 源向蓝牙 A2DP 推送交错立体声 PCM（bits=16/24，24-bit 为 3 字节小端打包）。 */
bool audio_route_bt_push_pcm(const void *pcm, size_t frames,
                             uint32_t sample_rate, uint8_t bits);
bool audio_route_bt_push_pcm_s16(const int16_t *pcm, size_t frames, uint32_t sample_rate);
bool audio_route_bt_push_pcm_s24(const uint8_t *pcm, size_t frames, uint32_t sample_rate);

/** 当前蓝牙输入是否处于 streaming（替代 BT 层对 usb_audio_is_streaming 的直接调用）。 */
bool audio_route_bt_input_active(void);

/** 距最近一次有效 PCM 的毫秒数（用于泵的静音保活判断）。 */
uint32_t audio_route_bt_input_idle_ms(void);

/** codec 协商完成后的目标格式请求；USB 激活时转发给 UAC2/主机工具。 */
bool audio_route_request_format(uint32_t rate, uint8_t bits);

/** USB alt setting 是否应控制蓝牙 A2DP 流。 */
bool audio_route_usb_controls_bt(void);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_AUDIO_ROUTE_H */
