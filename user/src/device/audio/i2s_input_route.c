/**
 * @file i2s_input_route.c
 * @brief 外部 I2S0 输入 -> 有线 I2S1 / 蓝牙 A2DP 路由实现（独占 sink）。
 */

#include "device/audio/i2s_input_route.h"

#include "device/audio/audio_route.h"
#include "device/audio/i2s_in.h"
#include "device/audio/i2s_out.h"
#include "device/audio/pcm_resample.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "i2s_route";

#define I2S_ROUTE_FRAMES    240U
#define I2S_ROUTE_OUT_CAP   260U
#define I2S_ROUTE_TIMEOUT_MS 100U
#define I2S_ROUTE_READ_TIMEOUT_MS 50U

static bool     s_wired_started;
static uint32_t s_out_rate;
static uint8_t  s_out_bits;
static uint32_t s_routed_frames;
static uint32_t s_errors;
static pcm_resampler_t s_rs;

static int16_t *s_pcm16;
static uint8_t *s_pcm24;
static uint8_t *s_out_buf;
static bool     s_bufs_ready;

static uint8_t *route_buf_alloc(size_t bytes)
{
    uint8_t *p = (uint8_t *)heap_caps_aligned_alloc(
        64U, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = (uint8_t *)heap_caps_aligned_alloc(
            64U, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    return p;
}

static bool route_bufs_ensure(void)
{
    if (s_bufs_ready) {
        return true;
    }
    s_pcm16 = (int16_t *)route_buf_alloc((size_t)I2S_ROUTE_FRAMES * 2U * sizeof(int16_t));
    s_pcm24 = route_buf_alloc((size_t)I2S_ROUTE_FRAMES * 6U);
    s_out_buf = route_buf_alloc((size_t)I2S_ROUTE_OUT_CAP * 6U);
    if (s_pcm16 == NULL || s_pcm24 == NULL || s_out_buf == NULL) {
        ESP_LOGE(TAG, "buffer alloc failed");
        return false;
    }
    s_bufs_ready = true;
    return true;
}

void i2s_input_route_release(void)
{
    if (s_wired_started) {
        i2s_out_stop();
        s_wired_started = false;
    }
    s_out_rate = 0U;
    s_out_bits = 0U;
    pcm_resampler_reset(&s_rs);
}

static void stop_wired(void)
{
    if (s_wired_started) {
        i2s_out_stop();
        s_wired_started = false;
    }
    s_out_rate = 0U;
    s_out_bits = 0U;
    pcm_resampler_reset(&s_rs);
}

bool i2s_input_route_poll(void)
{
    if (!route_bufs_ensure()) {
        return false;
    }
    const bool running = i2s_in_is_running() &&
                         audio_route_source() == AUDIO_ROUTE_SOURCE_I2S &&
                         audio_route_i2s_is_playing();
    if (!running) {
        stop_wired();
        return false;
    }
    const uint32_t rate = i2s_in_rate();
    const uint8_t bits = i2s_in_bits();
    if (rate == 0U || (bits != 16U && bits != 24U)) {
        stop_wired();
        return false;
    }

    const uint32_t gen = audio_route_generation();
    const audio_route_sink_t sink = audio_route_sink();

    const size_t frames = (bits == 16U)
                              ? i2s_in_read(s_pcm16, I2S_ROUTE_FRAMES, I2S_ROUTE_READ_TIMEOUT_MS)
                              : i2s_in_read_s24(s_pcm24, I2S_ROUTE_FRAMES, I2S_ROUTE_READ_TIMEOUT_MS);
    if (frames == 0U) {
        return false;
    }
    if (gen != audio_route_generation() ||
        audio_route_source() != AUDIO_ROUTE_SOURCE_I2S ||
        !audio_route_i2s_is_playing()) {
        stop_wired();
        return true;
    }

    if (sink == AUDIO_ROUTE_SINK_BT) {
        stop_wired();
        if (bits == 16U) {
            (void)audio_route_bt_push_pcm(s_pcm16, frames, rate, 16U);
        } else {
            (void)audio_route_bt_push_pcm(s_pcm24, frames, rate, 24U);
        }
        s_routed_frames += (uint32_t)frames;
        return true;
    }

    uint32_t target_rate = 0U;
    uint8_t target_bits = 0U;
    if (!audio_route_resolve_wired_format(rate, bits, &target_rate, &target_bits)) {
        stop_wired();
        return true;
    }
    if (!s_wired_started || s_out_rate != target_rate || s_out_bits != target_bits) {
        if (s_wired_started) {
            i2s_out_stop();
            s_wired_started = false;
        }
        if (!i2s_out_start(target_rate, target_bits)) {
            ++s_errors;
            ESP_LOGW(TAG, "wired output start failed %lu Hz/%u-bit",
                     (unsigned long)target_rate, (unsigned)target_bits);
            return true;
        }
        s_wired_started = true;
        s_out_rate = target_rate;
        s_out_bits = target_bits;
        pcm_resampler_reset(&s_rs);
    }

    const size_t out_frame_bytes = (target_bits == 24U) ? 6U : 4U;
    const size_t out_cap = ((size_t)I2S_ROUTE_OUT_CAP * 6U) / out_frame_bytes;
    const void *in_buf = (bits == 16U) ? (const void *)s_pcm16 : (const void *)s_pcm24;
    const size_t out_frames = pcm_resampler_process(&s_rs, in_buf, frames, bits,
                                                    rate, target_rate,
                                                    s_out_buf, target_bits, out_cap);
    if (gen != audio_route_generation() ||
        audio_route_source() != AUDIO_ROUTE_SOURCE_I2S ||
        audio_route_sink() != AUDIO_ROUTE_SINK_WIRED) {
        pcm_resampler_reset(&s_rs);
        return true;
    }
    if (out_frames > 0U) {
        bool ok;
        if (target_bits == 24U) {
            ok = i2s_out_write_s24(s_out_buf, out_frames, I2S_ROUTE_TIMEOUT_MS);
        } else {
            ok = i2s_out_write_s16((const int16_t *)(const void *)s_out_buf, out_frames,
                                   I2S_ROUTE_TIMEOUT_MS);
        }
        if (!ok) {
            ++s_errors;
            i2s_out_stop();
            s_wired_started = false;
            s_out_rate = 0U;
            s_out_bits = 0U;
            pcm_resampler_reset(&s_rs);
            return true;
        }
    }
    s_routed_frames += (uint32_t)frames;
    return true;
}

void i2s_input_route_get_stats(uint32_t *routed_frames, uint32_t *errors)
{
    if (routed_frames != NULL) *routed_frames = s_routed_frames;
    if (errors != NULL) *errors = s_errors;
}
