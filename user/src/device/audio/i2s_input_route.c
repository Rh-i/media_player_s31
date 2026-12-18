/**
 * @file i2s_input_route.c
 * @brief 外部 I2S0 输入 -> I2S1 有线输出 / 蓝牙 A2DP 路由实现。
 */

#include "device/audio/i2s_input_route.h"

#include "device/audio/audio_route.h"
#include "device/audio/i2s_in.h"
#include "device/audio/i2s_out.h"
#include "esp_log.h"

static const char *TAG = "i2s_route";

#define I2S_ROUTE_FRAMES 240U
#define I2S_ROUTE_TIMEOUT_MS 100U

static bool     s_wired_started;
static uint32_t s_out_rate;
static uint8_t  s_out_bits;
static uint32_t s_routed_frames;
static uint32_t s_errors;

static int16_t s_pcm16[I2S_ROUTE_FRAMES * 2U];
static uint8_t s_pcm24[I2S_ROUTE_FRAMES * 6U];

void i2s_input_route_release(void)
{
    if (s_wired_started) {
        i2s_out_stop();
        s_wired_started = false;
    }
}

void i2s_input_route_poll(void)
{
    const bool running = i2s_in_is_running() &&
                         audio_route_source() == AUDIO_ROUTE_SOURCE_I2S &&
                         audio_route_i2s_is_playing();
    if (!running) {
        if (s_wired_started) {
            i2s_out_stop();
            s_wired_started = false;
        }
        return;
    }
    const uint32_t rate = i2s_in_rate();
    const uint8_t bits = i2s_in_bits();
    if (rate == 0U || (bits != 16U && bits != 24U)) {
        return;
    }
    if (!s_wired_started || s_out_rate != rate || s_out_bits != bits) {
        if (i2s_out_is_running()) {
            i2s_out_stop();
        }
        if (i2s_out_start(rate, bits)) {
            s_wired_started = true;
            s_out_rate = rate;
            s_out_bits = bits;
        } else {
            s_wired_started = false;
            ++s_errors;
            ESP_LOGW(TAG, "wired output start failed %lu Hz/%u-bit",
                     (unsigned long)rate, (unsigned)bits);
        }
    }

    if (bits == 16U) {
        const size_t frames = i2s_in_read(s_pcm16, I2S_ROUTE_FRAMES, 10U);
        if (frames == 0U) {
            return;
        }
        if (s_wired_started) {
            if (!i2s_out_write_s16(s_pcm16, frames, I2S_ROUTE_TIMEOUT_MS)) {
                ++s_errors;
                i2s_out_stop();
                s_wired_started = false;
            }
        }
        (void)audio_route_bt_push_pcm(s_pcm16, frames, rate, 16U);
        s_routed_frames += (uint32_t)frames;
    } else {
        const size_t frames = i2s_in_read_s24(s_pcm24, I2S_ROUTE_FRAMES, 10U);
        if (frames == 0U) {
            return;
        }
        if (s_wired_started) {
            if (!i2s_out_write_s24(s_pcm24, frames, I2S_ROUTE_TIMEOUT_MS)) {
                ++s_errors;
                i2s_out_stop();
                s_wired_started = false;
            }
        }
        (void)audio_route_bt_push_pcm(s_pcm24, frames, rate, 24U);
        s_routed_frames += (uint32_t)frames;
    }
}

void i2s_input_route_get_stats(uint32_t *routed_frames, uint32_t *errors)
{
    if (routed_frames != NULL) *routed_frames = s_routed_frames;
    if (errors != NULL) *errors = s_errors;
}
