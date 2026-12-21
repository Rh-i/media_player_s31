/**
 * @file audio_route.c
 * @brief 音源/输出路由层实现（独占输入/输出 + 采样率策略）。
 */

#include "device/audio/audio_route.h"

#include <stdatomic.h>

#include "device/bt/btstack_avdtp_source.h"
#include "device/usb/uac2.h"

static _Atomic uint8_t  s_source = (uint8_t)AUDIO_ROUTE_SOURCE_USB;
static _Atomic uint8_t  s_sink = (uint8_t)AUDIO_ROUTE_SINK_BT;
static _Atomic bool     s_sd_playing;
static _Atomic bool     s_i2s_playing;
static _Atomic uint32_t s_generation;
static _Atomic uint32_t s_wired_req_rate;   /* 0 = 跟随输入 */
static _Atomic uint8_t  s_wired_req_bits;   /* 0/16/24; 0 = 跟随输入 */

static const uint32_t k_supported_rates[] = {
    8000U, 16000U, 32000U, 44100U, 48000U,
    88200U, 96000U, 176400U, 192000U,
};

bool audio_route_rate_supported(uint32_t rate_hz)
{
    for (size_t i = 0U; i < sizeof(k_supported_rates) / sizeof(k_supported_rates[0]); ++i) {
        if (k_supported_rates[i] == rate_hz) {
            return true;
        }
    }
    return false;
}

void audio_route_init(void)
{
    atomic_store(&s_source, (uint8_t)AUDIO_ROUTE_SOURCE_USB);
    atomic_store(&s_sink, (uint8_t)AUDIO_ROUTE_SINK_BT);
    atomic_store(&s_sd_playing, false);
    atomic_store(&s_i2s_playing, false);
    atomic_store(&s_generation, 0U);
    atomic_store(&s_wired_req_rate, 0U);
    atomic_store(&s_wired_req_bits, 0U);
}

uint32_t audio_route_generation(void)
{
    return atomic_load(&s_generation);
}

void audio_route_sd_set_playing(bool playing)
{
    atomic_store(&s_sd_playing, playing);
}

bool audio_route_sd_is_playing(void)
{
    return atomic_load(&s_sd_playing);
}

void audio_route_i2s_set_playing(bool playing)
{
    atomic_store(&s_i2s_playing, playing);
}

bool audio_route_i2s_is_playing(void)
{
    return atomic_load(&s_i2s_playing);
}

audio_route_source_t audio_route_source(void)
{
    return (audio_route_source_t)atomic_load(&s_source);
}

audio_route_sink_t audio_route_sink(void)
{
    return (audio_route_sink_t)atomic_load(&s_sink);
}

bool audio_route_source_select(audio_route_source_t source)
{
    if (source != AUDIO_ROUTE_SOURCE_USB && source != AUDIO_ROUTE_SOURCE_SD &&
        source != AUDIO_ROUTE_SOURCE_I2S) {
        return false;
    }
    atomic_store(&s_source, (uint8_t)source);
    atomic_fetch_add(&s_generation, 1U);
    return true;
}

bool audio_route_sink_select(audio_route_sink_t sink)
{
    if (sink != AUDIO_ROUTE_SINK_BT && sink != AUDIO_ROUTE_SINK_WIRED) {
        return false;
    }
    atomic_store(&s_sink, (uint8_t)sink);
    if (sink == AUDIO_ROUTE_SINK_WIRED) {
        /* UAC2 输入→有线输出时不受蓝牙 codec 目标格式约束：清掉旧主机
           格式请求，让 UAC2 重新向主机公开全部支持采样率。 */
        usb_audio_clear_request();
    }
    atomic_fetch_add(&s_generation, 1U);
    return true;
}

bool audio_route_wired_format_set(uint32_t rate_hz, uint8_t bits)
{
    if (rate_hz != 0U && !audio_route_rate_supported(rate_hz)) {
        return false;
    }
    if (bits != 0U && bits != 16U && bits != 24U) {
        return false;
    }
    const uint32_t old_rate = atomic_load(&s_wired_req_rate);
    const uint8_t old_bits = atomic_load(&s_wired_req_bits);
    atomic_store(&s_wired_req_rate, rate_hz);
    atomic_store(&s_wired_req_bits, bits);
    if (old_rate != rate_hz || old_bits != bits) {
        atomic_fetch_add(&s_generation, 1U);
    }
    return true;
}

void audio_route_wired_format_get(uint32_t *rate_hz, uint8_t *bits)
{
    if (rate_hz != NULL) *rate_hz = atomic_load(&s_wired_req_rate);
    if (bits != NULL) *bits = atomic_load(&s_wired_req_bits);
}

bool audio_route_resolve_wired_format(uint32_t src_rate, uint8_t src_bits,
                                      uint32_t *out_rate, uint8_t *out_bits)
{
    if (src_rate < 8000U || src_rate > 192000U || out_rate == NULL || out_bits == NULL) {
        return false;
    }
    const uint32_t req_rate = atomic_load(&s_wired_req_rate);
    const uint8_t req_bits = atomic_load(&s_wired_req_bits);
    if (req_rate != 0U && req_rate > src_rate) {
        /* 有线输出不允许升采样；保留目标选择但当前源无效（静音提示）。 */
        return false;
    }
    const uint32_t effective_src_bits = (src_bits > 16U) ? 24U : 16U;
    const uint32_t rate = (req_rate != 0U) ? req_rate : src_rate;
    const uint32_t bits = (req_bits != 0U) ? (uint32_t)req_bits : effective_src_bits;
    *out_rate = rate;
    *out_bits = (uint8_t)bits;
    return true;
}

bool audio_route_bt_rate_allowed(uint32_t src_rate, uint32_t dst_rate)
{
    if (src_rate == 0U || dst_rate == 0U) {
        return false;
    }
    if (dst_rate <= src_rate) {
        return true;
    }
    /* 唯一允许的升采样：蓝牙 44.1k -> 48k。 */
    return src_rate == 44100U && dst_rate == 48000U;
}

bool audio_route_bt_input_active(void)
{
    if (atomic_load(&s_sink) != (uint8_t)AUDIO_ROUTE_SINK_BT) {
        return false;
    }
    const uint8_t source = atomic_load(&s_source);
    if (source == (uint8_t)AUDIO_ROUTE_SOURCE_USB) {
        return usb_audio_is_streaming();
    }
    if (source == (uint8_t)AUDIO_ROUTE_SOURCE_SD) {
        return atomic_load(&s_sd_playing);
    }
    if (source == (uint8_t)AUDIO_ROUTE_SOURCE_I2S) {
        return atomic_load(&s_i2s_playing);
    }
    return false;
}

uint32_t audio_route_bt_input_idle_ms(void)
{
    if (atomic_load(&s_sink) != (uint8_t)AUDIO_ROUTE_SINK_BT) {
        return UINT32_MAX;
    }
    const uint8_t source = atomic_load(&s_source);
    if (source == (uint8_t)AUDIO_ROUTE_SOURCE_USB) {
        return a2dp_source_usb_pcm_idle_ms();
    }
    if (source == (uint8_t)AUDIO_ROUTE_SOURCE_SD) {
        /* 解码任务按整帧输出，帧间隔可能超过 20 ms；播放期间不按空闲处理。 */
        return atomic_load(&s_sd_playing) ? 0U : UINT32_MAX;
    }
    if (source == (uint8_t)AUDIO_ROUTE_SOURCE_I2S) {
        return atomic_load(&s_i2s_playing) ? 0U : UINT32_MAX;
    }
    return UINT32_MAX;
}

bool audio_route_bt_push_pcm(const void *pcm, size_t frames,
                             uint32_t sample_rate, uint8_t bits)
{
    if (pcm == NULL || frames == 0U ||
        (bits != 16U && bits != 24U) ||
        atomic_load(&s_sink) != (uint8_t)AUDIO_ROUTE_SINK_BT) {
        return false;
    }
    const uint8_t source = atomic_load(&s_source);
    if (source == (uint8_t)AUDIO_ROUTE_SOURCE_SD) {
        if (!atomic_load(&s_sd_playing)) {
            return false;
        }
    } else if (source == (uint8_t)AUDIO_ROUTE_SOURCE_I2S) {
        if (!atomic_load(&s_i2s_playing)) {
            return false;
        }
    } else {
        return false;
    }
    uint32_t bt_rate = 0U;
    uint8_t bt_bits = 0U;
    if (!a2dp_source_get_pcm_format(&bt_rate, &bt_bits)) {
        return false;
    }
    if (!audio_route_bt_rate_allowed(sample_rate, bt_rate)) {
        return false;
    }
    return a2dp_source_push_pcm(pcm, frames, sample_rate, bits);
}

bool audio_route_bt_push_pcm_s16(const int16_t *pcm, size_t frames, uint32_t sample_rate)
{
    return audio_route_bt_push_pcm(pcm, frames, sample_rate, 16U);
}

bool audio_route_bt_push_pcm_s24(const uint8_t *pcm, size_t frames, uint32_t sample_rate)
{
    return audio_route_bt_push_pcm(pcm, frames, sample_rate, 24U);
}

bool audio_route_request_format(uint32_t rate, uint8_t bits)
{
    const bool valid = rate != 0U && (bits == 16U || bits == 24U);
    if (atomic_load(&s_source) == (uint8_t)AUDIO_ROUTE_SOURCE_USB) {
        if (atomic_load(&s_sink) == (uint8_t)AUDIO_ROUTE_SINK_BT) {
            return usb_audio_request_format(rate, bits);
        }
        /* 蓝牙编码器只控制 UAC2→蓝牙路径的主机格式；有线输出时保持
           UAC2 输入格式独立可配，不被 codec 的 48k/16 请求拉低。 */
        usb_audio_clear_request();
    }
    /* 非 USB 源或非蓝牙输出：由路由/重采样器处理目标格式，不向主机发 USBREQ。 */
    return valid;
}

bool audio_route_usb_controls_bt(void)
{
    return atomic_load(&s_source) == (uint8_t)AUDIO_ROUTE_SOURCE_USB &&
           atomic_load(&s_sink) == (uint8_t)AUDIO_ROUTE_SINK_BT;
}
