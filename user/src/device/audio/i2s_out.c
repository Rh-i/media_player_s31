/**
 * @file i2s_out.c
 * @brief 有线音频输出（I2S1 TX）实现。
 */

#include "device/audio/i2s_out.h"

#include <string.h>

#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "i2s_out";

#ifndef CONFIG_MEDIA_I2S_OUT_BCLK_GPIO
#define CONFIG_MEDIA_I2S_OUT_BCLK_GPIO 54
#endif
#ifndef CONFIG_MEDIA_I2S_OUT_WS_GPIO
#define CONFIG_MEDIA_I2S_OUT_WS_GPIO 55
#endif
#ifndef CONFIG_MEDIA_I2S_OUT_DOUT_GPIO
#define CONFIG_MEDIA_I2S_OUT_DOUT_GPIO 56
#endif
#ifndef CONFIG_MEDIA_I2S_OUT_MCLK_GPIO
#define CONFIG_MEDIA_I2S_OUT_MCLK_GPIO 35
#endif
#if CONFIG_MEDIA_I2S_OUT_MCLK_GPIO >= 0
#define I2S_OUT_MCLK_PIN ((gpio_num_t)CONFIG_MEDIA_I2S_OUT_MCLK_GPIO)
#else
#define I2S_OUT_MCLK_PIN I2S_GPIO_UNUSED
#endif

static i2s_chan_handle_t s_tx;
static bool s_running;
static uint32_t s_rate;
static uint8_t s_bits = 16U;
static volatile uint8_t s_volume = 100U;
static uint32_t s_bytes_written;

static i2s_std_clk_config_t make_clk_cfg(uint32_t rate_hz, uint8_t bits)
{
    i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG(rate_hz);
#ifndef CONFIG_IDF_TARGET_ESP32
    if (rate_hz >= 88200U) {
        clk.clk_src = I2S_CLK_SRC_APLL;
        clk.mclk_multiple = (bits == 24U) ? I2S_MCLK_MULTIPLE_192
                                          : I2S_MCLK_MULTIPLE_128;
    } else if (bits == 24U) {
        clk.mclk_multiple = I2S_MCLK_MULTIPLE_384;
    }
#else
    if (bits == 24U) {
        clk.mclk_multiple = I2S_MCLK_MULTIPLE_384;
    }
#endif
    return clk;
}

static bool create_tx(uint32_t rate_hz, uint8_t bits)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 4;
    chan_cfg.dma_frame_num = (bits == 24U) ? 243U : 240U;
    chan_cfg.auto_clear = true;

    esp_err_t err = i2s_new_channel(&chan_cfg, &s_tx, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "new channel failed: %s", esp_err_to_name(err));
        s_tx = NULL;
        return false;
    }
    i2s_std_config_t cfg = {
        .clk_cfg = make_clk_cfg(rate_hz, bits),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            (bits == 24U) ? I2S_DATA_BIT_WIDTH_24BIT : I2S_DATA_BIT_WIDTH_16BIT,
            I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_OUT_MCLK_PIN,
            .bclk = (gpio_num_t)CONFIG_MEDIA_I2S_OUT_BCLK_GPIO,
            .ws = (gpio_num_t)CONFIG_MEDIA_I2S_OUT_WS_GPIO,
            .dout = (gpio_num_t)CONFIG_MEDIA_I2S_OUT_DOUT_GPIO,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    err = i2s_channel_init_std_mode(s_tx, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "init std mode failed: %s", esp_err_to_name(err));
        i2s_del_channel(s_tx);
        s_tx = NULL;
        return false;
    }
    return true;
}

bool i2s_out_init(void)
{
    if (s_tx != NULL) {
        return true;
    }
    return create_tx(48000U, 16U);
}

bool i2s_out_start(uint32_t rate_hz, uint8_t bits)
{
    if (rate_hz == 0U || (bits != 16U && bits != 24U)) {
        return false;
    }
    if (s_running) {
        i2s_out_stop();
    }
    if (s_tx == NULL || s_bits != bits) {
        if (s_tx != NULL) {
            i2s_del_channel(s_tx);
            s_tx = NULL;
        }
        if (!create_tx(rate_hz, bits)) {
            return false;
        }
    } else {
        i2s_std_clk_config_t clk = make_clk_cfg(rate_hz, bits);
        esp_err_t err = i2s_channel_reconfig_std_clock(s_tx, &clk);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "reconfig clock failed: %s", esp_err_to_name(err));
            i2s_del_channel(s_tx);
            s_tx = NULL;
            if (!create_tx(rate_hz, bits)) {
                return false;
            }
        }
    }
    esp_err_t err = i2s_channel_enable(s_tx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "enable failed: %s", esp_err_to_name(err));
        return false;
    }
    s_rate = rate_hz;
    s_bits = bits;
    s_running = true;
    ESP_LOGI(TAG, "started %lu Hz %u-bit pins bclk=%d ws=%d dout=%d mclk=%d",
             (unsigned long)rate_hz, (unsigned)bits,
             CONFIG_MEDIA_I2S_OUT_BCLK_GPIO, CONFIG_MEDIA_I2S_OUT_WS_GPIO,
             CONFIG_MEDIA_I2S_OUT_DOUT_GPIO, CONFIG_MEDIA_I2S_OUT_MCLK_GPIO);
    return true;
}

void i2s_out_stop(void)
{
    if (s_tx != NULL && s_running) {
        (void)i2s_channel_disable(s_tx);
    }
    s_running = false;
}

bool i2s_out_is_running(void)
{
    return s_running;
}

uint32_t i2s_out_rate(void)
{
    return s_rate;
}

uint8_t i2s_out_bits(void)
{
    return s_bits;
}

void i2s_out_set_volume(uint8_t percent)
{
    if (percent > 100U) {
        percent = 100U;
    }
    s_volume = percent;
}

uint8_t i2s_out_volume(void)
{
    return s_volume;
}

uint32_t i2s_out_bytes_written(void)
{
    return s_bytes_written;
}

bool i2s_out_write_s16(const int16_t *pcm, size_t frames, uint32_t timeout_ms)
{
    if (!s_running || s_tx == NULL || pcm == NULL || frames == 0U) {
        return false;
    }
    const uint8_t vol = s_volume;
    const int32_t gain = (vol == 100U) ? 256 : (int32_t)vol * 256 / 100;

    if (s_bits == 16U) {
        int16_t buf[240U * 2U];
        size_t pos = 0U;
        while (pos < frames) {
            size_t n = frames - pos;
            if (n > 240U) {
                n = 240U;
            }
            for (size_t k = 0U; k < n * 2U; ++k) {
                int32_t v = ((int32_t)pcm[pos * 2U + k] * gain) >> 8;
                if (v > 32767) v = 32767;
                if (v < -32768) v = -32768;
                buf[k] = (int16_t)v;
            }
            size_t written = 0U;
            if (i2s_channel_write(s_tx, buf, n * 2U * sizeof(int16_t), &written, timeout_ms) != ESP_OK) {
                return false;
            }
            s_bytes_written += (uint32_t)written;
            pos += n;
        }
        return true;
    }

    /* 24-bit 模式：S16 左对齐扩展为 24-bit（3 字节/样点），再做软件增益。 */
    uint8_t buf[240U * 6U];
    size_t pos = 0U;
    while (pos < frames) {
        size_t n = frames - pos;
        if (n > 240U) {
            n = 240U;
        }
        for (size_t k = 0U; k < n * 2U; ++k) {
            int32_t v = ((int32_t)pcm[pos * 2U + k] * gain) >> 8; /* 16-bit 值 */
            int32_t v24 = v << 8;
            if (v24 > 8388607) v24 = 8388607;
            if (v24 < -8388608) v24 = -8388608;
            uint32_t u = (uint32_t)v24 & 0xFFFFFFU;
            buf[k * 3U + 0U] = (uint8_t)(u & 0xFFU);
            buf[k * 3U + 1U] = (uint8_t)((u >> 8) & 0xFFU);
            buf[k * 3U + 2U] = (uint8_t)((u >> 16) & 0xFFU);
        }
        size_t written = 0U;
        if (i2s_channel_write(s_tx, buf, n * 6U, &written, timeout_ms) != ESP_OK) {
            return false;
        }
        s_bytes_written += (uint32_t)written;
        pos += n;
    }
    return true;
}

bool i2s_out_write_s24(const uint8_t *pcm, size_t frames, uint32_t timeout_ms)
{
    if (!s_running || s_tx == NULL || pcm == NULL || frames == 0U || s_bits != 24U) {
        return false;
    }
    const uint8_t vol = s_volume;
    const int32_t gain = (vol == 100U) ? 256 : (int32_t)vol * 256 / 100;
    if (gain == 256) {
        size_t pos = 0U;
        while (pos < frames) {
            size_t n = frames - pos;
            if (n > 240U) {
                n = 240U;
            }
            size_t written = 0U;
            if (i2s_channel_write(s_tx, pcm + pos * 6U, n * 6U, &written, timeout_ms) != ESP_OK) {
                return false;
            }
            s_bytes_written += (uint32_t)written;
            pos += n;
        }
        return true;
    }
    uint8_t buf[240U * 6U];
    size_t pos = 0U;
    while (pos < frames) {
        size_t n = frames - pos;
        if (n > 240U) {
            n = 240U;
        }
        for (size_t k = 0U; k < n * 2U; ++k) {
            const uint8_t *s = &pcm[(pos * 2U + k) * 3U];
            int32_t v = (int32_t)((uint32_t)s[0] | ((uint32_t)s[1] << 8) | ((uint32_t)s[2] << 16));
            if ((v & 0x800000) != 0) {
                v |= ~0xFFFFFF;
            }
            v = (v * gain) >> 8;
            if (v > 8388607) v = 8388607;
            if (v < -8388608) v = -8388608;
            uint32_t u = (uint32_t)v & 0xFFFFFFU;
            buf[k * 3U + 0U] = (uint8_t)(u & 0xFFU);
            buf[k * 3U + 1U] = (uint8_t)((u >> 8) & 0xFFU);
            buf[k * 3U + 2U] = (uint8_t)((u >> 16) & 0xFFU);
        }
        size_t written = 0U;
        if (i2s_channel_write(s_tx, buf, n * 6U, &written, timeout_ms) != ESP_OK) {
            return false;
        }
        s_bytes_written += (uint32_t)written;
        pos += n;
    }
    return true;
}
