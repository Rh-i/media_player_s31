/**
 * @file audio_route.c
 * @brief 音源/输出路由层实现（M2：USB 源 -> 蓝牙 sink 行为保持）。
 */

#include "device/audio/audio_route.h"

#include <stdatomic.h>

#include "device/bt/btstack_avdtp_source.h"
#include "device/usb/uac2.h"

static _Atomic uint8_t s_source = (uint8_t)AUDIO_ROUTE_SOURCE_USB;
static _Atomic uint8_t s_sink = (uint8_t)AUDIO_ROUTE_SINK_BT;
static _Atomic bool    s_sd_playing;
static _Atomic bool    s_i2s_playing;

void audio_route_init(void)
{
    atomic_store(&s_source, (uint8_t)AUDIO_ROUTE_SOURCE_USB);
    atomic_store(&s_sink, (uint8_t)AUDIO_ROUTE_SINK_BT);
    atomic_store(&s_sd_playing, false);
    atomic_store(&s_i2s_playing, false);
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
    return true;
}

bool audio_route_sink_select(audio_route_sink_t sink)
{
    if (sink != AUDIO_ROUTE_SINK_BT && sink != AUDIO_ROUTE_SINK_WIRED) {
        return false;
    }
    atomic_store(&s_sink, (uint8_t)sink);
    return true;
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
    if (atomic_load(&s_source) == (uint8_t)AUDIO_ROUTE_SOURCE_USB) {
        return usb_audio_request_format(rate, bits);
    }
    /* 非 USB 源：由路由/重采样器处理目标格式，不向主机发 USBREQ。 */
    return rate != 0U && (bits == 16U || bits == 24U);
}

bool audio_route_usb_controls_bt(void)
{
    return atomic_load(&s_source) == (uint8_t)AUDIO_ROUTE_SOURCE_USB &&
           atomic_load(&s_sink) == (uint8_t)AUDIO_ROUTE_SINK_BT;
}
