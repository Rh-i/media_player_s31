/**
 * @file usb_wired_route.c
 * @brief UAC2 USB PCM -> 有线 I2S1 输出实现。
 */

#include "device/audio/usb_wired_route.h"

#include <string.h>

#include "device/audio/audio_route.h"
#include "device/audio/i2s_out.h"
#include "device/audio/pcm_resample.h"
#include "device/usb/uac2.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "usb_wired";

#define USB_WIRED_RING_FRAMES   1024U
#define USB_WIRED_POLL_FRAMES   240U
#define USB_WIRED_OUT_CAP       512U
#define USB_WIRED_IDLE_MS       150U
#define USB_WIRED_WRITE_MS      100U

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t *s_ring;
static uint32_t s_head;
static uint32_t s_tail;
static uint8_t  s_ring_bits;
static bool     s_ring_ready;

static bool     s_started;
static uint32_t s_out_rate;
static uint8_t  s_out_bits;
static TickType_t s_last_data_tick;
static bool     s_had_data;

static pcm_resampler_t s_rs;
static uint8_t *s_in_buf;
static uint8_t *s_out_buf;

static usb_wired_route_stats_t s_stats;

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

static uint8_t *slot_ptr(uint32_t idx)
{
    return s_ring + (size_t)(idx % USB_WIRED_RING_FRAMES) * 6U;
}

void usb_wired_route_init(void)
{
    if (s_ring_ready) {
        return;
    }
    const size_t ring_bytes = (size_t)USB_WIRED_RING_FRAMES * 6U;
    s_ring = route_buf_alloc(ring_bytes);
    s_in_buf = route_buf_alloc((size_t)USB_WIRED_POLL_FRAMES * 6U);
    s_out_buf = route_buf_alloc((size_t)USB_WIRED_OUT_CAP * 6U);
    if (s_ring == NULL || s_in_buf == NULL || s_out_buf == NULL) {
        ESP_LOGE(TAG, "buffer alloc failed");
        return;
    }
    memset(s_ring, 0, ring_bytes);
    memset(&s_stats, 0, sizeof(s_stats));
    pcm_resampler_reset(&s_rs);
    s_ring_ready = true;
}

static void stop_output(void)
{
    if (s_started) {
        i2s_out_stop();
        s_started = false;
    }
    s_had_data = false;
    pcm_resampler_reset(&s_rs);
}

void usb_wired_route_clear(void)
{
    stop_output();
    if (!s_ring_ready) {
        return;
    }
    portENTER_CRITICAL_SAFE(&s_mux);
    s_head = 0U;
    s_tail = 0U;
    s_ring_bits = 0U;
    portEXIT_CRITICAL_SAFE(&s_mux);
    s_stats.active = false;
}

static void ring_push(const void *pcm, size_t frames, uint8_t bits)
{
    if (!s_ring_ready || pcm == NULL || frames == 0U) {
        return;
    }
    if (frames > USB_WIRED_RING_FRAMES) {
        frames = USB_WIRED_RING_FRAMES;
    }
    const size_t frame_bytes = (bits == 24U) ? 6U : 4U;
    const uint8_t *src = (const uint8_t *)pcm;
    portENTER_CRITICAL_SAFE(&s_mux);
    if (s_ring_bits != bits) {
        s_head = 0U;
        s_tail = 0U;
        s_ring_bits = bits;
    }
    const uint32_t used = s_head - s_tail;
    const uint32_t free_frames = USB_WIRED_RING_FRAMES - used;
    if ((uint32_t)frames > free_frames) {
        s_stats.drop_frames += (uint32_t)frames;
        portEXIT_CRITICAL_SAFE(&s_mux);
        return;
    }
    for (size_t i = 0U; i < frames; ++i) {
        uint8_t *dst = slot_ptr(s_head + (uint32_t)i);
        memcpy(dst, src + i * frame_bytes, frame_bytes);
        if (frame_bytes == 4U) {
            dst[4] = 0U;
            dst[5] = 0U;
        }
    }
    s_head += (uint32_t)frames;
    portEXIT_CRITICAL_SAFE(&s_mux);
}

void usb_wired_route_push_s16(const int16_t *pcm, size_t frames)
{
    ring_push(pcm, frames, 16U);
}

void usb_wired_route_push_s24(const uint8_t *pcm, size_t frames)
{
    ring_push(pcm, frames, 24U);
}

static size_t ring_take(uint8_t *dst, size_t max_frames, uint8_t *bits_out)
{
    if (!s_ring_ready || dst == NULL || max_frames == 0U) {
        return 0U;
    }
    size_t n = 0U;
    portENTER_CRITICAL_SAFE(&s_mux);
    const uint32_t avail = s_head - s_tail;
    n = (avail < max_frames) ? (size_t)avail : max_frames;
    if (n > 0U) {
        const uint8_t bits = (s_ring_bits == 24U) ? 24U : 16U;
        const size_t frame_bytes = (bits == 24U) ? 6U : 4U;
        for (size_t i = 0U; i < n; ++i) {
            const uint8_t *src = slot_ptr(s_tail + (uint32_t)i);
            memcpy(dst + i * frame_bytes, src, frame_bytes);
        }
        s_tail += (uint32_t)n;
    }
    if (bits_out != NULL) {
        *bits_out = (s_ring_bits == 24U) ? 24U : 16U;
    }
    portEXIT_CRITICAL_SAFE(&s_mux);
    return n;
}

bool usb_wired_route_poll(void)
{
    if (!s_ring_ready) {
        return false;
    }
    if (audio_route_source() != AUDIO_ROUTE_SOURCE_USB ||
        audio_route_sink() != AUDIO_ROUTE_SINK_WIRED ||
        !usb_audio_is_streaming()) {
        usb_wired_route_clear();
        return false;
    }

    uint32_t in_rate = 0U;
    uint8_t in_bits = 0U;
    usb_audio_get_format(&in_rate, &in_bits, NULL);
    if (in_rate == 0U || (in_bits != 16U && in_bits != 24U)) {
        stop_output();
        return false;
    }

    uint32_t out_rate = 0U;
    uint8_t out_bits = 0U;
    if (!audio_route_resolve_wired_format(in_rate, in_bits, &out_rate, &out_bits)) {
        /* 目标采样率高于输入：不允许升采样，保持静音并提示。 */
        stop_output();
        return false;
    }

    if (!s_started || s_out_rate != out_rate || s_out_bits != out_bits) {
        if (s_started) {
            i2s_out_stop();
            s_started = false;
        }
        if (!i2s_out_start(out_rate, out_bits)) {
            s_stats.errors++;
            return false;
        }
        s_started = true;
        s_out_rate = out_rate;
        s_out_bits = out_bits;
        pcm_resampler_reset(&s_rs);
        s_had_data = false;
    }

    const uint32_t gen = audio_route_generation();
    uint8_t ring_bits = 16U;
    const size_t n = ring_take(s_in_buf, USB_WIRED_POLL_FRAMES, &ring_bits);
    const TickType_t now = xTaskGetTickCount();
    if (n == 0U) {
        if (s_had_data && (now - s_last_data_tick) > pdMS_TO_TICKS(80)) {
            s_stats.underruns++;
        }
        if (!s_had_data || (now - s_last_data_tick) > pdMS_TO_TICKS(USB_WIRED_IDLE_MS)) {
            stop_output();
        }
        return false;
    }
    s_last_data_tick = now;
    s_had_data = true;

    if (gen != audio_route_generation() ||
        audio_route_source() != AUDIO_ROUTE_SOURCE_USB ||
        audio_route_sink() != AUDIO_ROUTE_SINK_WIRED) {
        pcm_resampler_reset(&s_rs);
        return false;
    }

    const size_t frame_bytes_out = (out_bits == 24U) ? 6U : 4U;
    const size_t out_cap = ((size_t)USB_WIRED_OUT_CAP * 6U) / frame_bytes_out;
    const size_t out_frames = pcm_resampler_process(&s_rs, s_in_buf, n, ring_bits,
                                                    in_rate, out_rate,
                                                    s_out_buf, out_bits, out_cap);
    if (out_frames == 0U) {
        return false;
    }
    if (gen != audio_route_generation() ||
        audio_route_source() != AUDIO_ROUTE_SOURCE_USB ||
        audio_route_sink() != AUDIO_ROUTE_SINK_WIRED) {
        pcm_resampler_reset(&s_rs);
        return false;
    }
    bool ok;
    if (out_bits == 24U) {
        ok = i2s_out_write_s24(s_out_buf, out_frames, USB_WIRED_WRITE_MS);
    } else {
        ok = i2s_out_write_s16((const int16_t *)(const void *)s_out_buf, out_frames,
                               USB_WIRED_WRITE_MS);
    }
    if (!ok) {
        s_stats.errors++;
        stop_output();
        return false;
    }
    s_stats.in_frames += (uint32_t)n;
    s_stats.out_frames += (uint32_t)out_frames;
    s_stats.out_rate = out_rate;
    s_stats.out_bits = out_bits;
    s_stats.active = true;
    return true;
}

void usb_wired_route_get_stats(usb_wired_route_stats_t *out)
{
    if (out == NULL) {
        return;
    }
    portENTER_CRITICAL_SAFE(&s_mux);
    *out = s_stats;
    portEXIT_CRITICAL_SAFE(&s_mux);
}
