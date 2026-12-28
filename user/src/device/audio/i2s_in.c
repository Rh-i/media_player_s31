/**
 * @file i2s_in.c
 * @brief 外部 I2S 输入（I2S0 RX）实现。
 */

#include "device/audio/i2s_in.h"

#include <string.h>

#include "bsp/board_pins.h"

#include "driver/i2s_std.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "i2s_in";

#if BOARD_I2S0_MCLK_GPIO >= 0
#define I2S_IN_MCLK_PIN ((gpio_num_t)BOARD_I2S0_MCLK_GPIO)
#else
#define I2S_IN_MCLK_PIN I2S_GPIO_UNUSED
#endif

static i2s_chan_handle_t s_rx;
static bool s_running;
static uint32_t s_rate;
static uint8_t s_bits;
static i2s_in_role_t s_role = I2S_IN_ROLE_SLAVE;
static uint32_t s_bytes_read;
static uint32_t s_frames_read;

static i2s_std_clk_config_t make_clk_cfg(uint32_t rate_hz, uint8_t bits)
{
    i2s_std_clk_config_t clk = I2S_STD_CLK_DEFAULT_CONFIG(rate_hz);
#ifndef CONFIG_IDF_TARGET_ESP32
    if (rate_hz >= 88200U) {
        /* XTAL 40 MHz 在 96k 下不够 mclk*2；改用音频 APLL 并降低 mclk 倍数。 */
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

static bool create_rx(uint32_t rate_hz, uint8_t bits, i2s_in_role_t role)
{
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(
        I2S_NUM_0, (role == I2S_IN_ROLE_SLAVE) ? I2S_ROLE_SLAVE : I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 4;
    chan_cfg.dma_frame_num = (bits == 24U) ? 240U : 240U;
    if (bits == 24U) {
        chan_cfg.dma_frame_num = 243U; /* 24-bit: frame 数需为 3 的倍数 */
    }
    chan_cfg.auto_clear = true;

    esp_err_t err = i2s_new_channel(&chan_cfg, NULL, &s_rx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "new channel failed: %s", esp_err_to_name(err));
        s_rx = NULL;
        return false;
    }

    i2s_std_config_t cfg = {
        .clk_cfg = make_clk_cfg(rate_hz, bits),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(
            (bits == 24U) ? I2S_DATA_BIT_WIDTH_24BIT : I2S_DATA_BIT_WIDTH_16BIT,
            I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            /* Final board exposes I2S0_MCLK=GPIO52 on SH1.0-10P. S31 can
               only drive MCLK as an output; in slave role leave it unused
               so an external clock source is never fought. */
            .mclk = (role == I2S_IN_ROLE_MASTER) ? I2S_IN_MCLK_PIN : I2S_GPIO_UNUSED,
            .bclk = (gpio_num_t)BOARD_I2S0_BCLK_GPIO,
            .ws = (gpio_num_t)BOARD_I2S0_WS_GPIO,
            .dout = I2S_GPIO_UNUSED,
            .din = (gpio_num_t)BOARD_I2S0_DIN_GPIO,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    err = i2s_channel_init_std_mode(s_rx, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "init std mode failed: %s", esp_err_to_name(err));
        i2s_del_channel(s_rx);
        s_rx = NULL;
        return false;
    }
    return true;
}

bool i2s_in_init(void)
{
    if (s_rx != NULL) {
        return true;
    }
    s_role = I2S_IN_ROLE_SLAVE;
#ifdef CONFIG_MEDIA_I2S_IN_DEFAULT_MASTER
    s_role = I2S_IN_ROLE_MASTER;
#endif
    return create_rx(48000U, 16U, s_role);
}

bool i2s_in_start(uint32_t rate_hz, uint8_t bits, i2s_in_role_t role)
{
    if (rate_hz == 0U || (bits != 16U && bits != 24U)) {
        return false;
    }
    if (s_running) {
        i2s_in_stop();
    }
    /* 每次启动/改格式/改角色都重建 RX 通道：slave 模式下在线重配
       clock/slot 容易失败，重建开销很小且状态确定。 */
    if (s_rx != NULL) {
        i2s_del_channel(s_rx);
        s_rx = NULL;
    }
    if (!create_rx(rate_hz, bits, role)) {
        return false;
    }
    s_role = role;
    esp_err_t err = i2s_channel_enable(s_rx);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "enable failed: %s", esp_err_to_name(err));
        i2s_del_channel(s_rx);
        s_rx = NULL;
        return false;
    }
    s_rate = rate_hz;
    s_bits = bits;
    s_running = true;
    ESP_LOGI(TAG, "started %lu Hz %u-bit role=%s pins bclk=%d ws=%d din=%d mclk=%d",
             (unsigned long)rate_hz, (unsigned)bits,
             (role == I2S_IN_ROLE_SLAVE) ? "slave" : "master",
             BOARD_I2S0_BCLK_GPIO, BOARD_I2S0_WS_GPIO,
             BOARD_I2S0_DIN_GPIO,
             (role == I2S_IN_ROLE_MASTER) ? BOARD_I2S0_MCLK_GPIO : -1);
    return true;
}

void i2s_in_stop(void)
{
    if (s_rx != NULL && s_running) {
        (void)i2s_channel_disable(s_rx);
    }
    s_running = false;
}

bool i2s_in_is_running(void)
{
    return s_running;
}

uint32_t i2s_in_rate(void)
{
    return s_rate;
}

uint8_t i2s_in_bits(void)
{
    return s_bits;
}

i2s_in_role_t i2s_in_role(void)
{
    return s_role;
}

uint32_t i2s_in_bytes_read(void)
{
    return s_bytes_read;
}

uint32_t i2s_in_frames_read(void)
{
    return s_frames_read;
}

size_t i2s_in_read(int16_t *out, size_t max_frames, uint32_t timeout_ms)
{
    if (!s_running || s_rx == NULL || out == NULL || s_bits != 16U || max_frames == 0U) {
        return 0U;
    }
    const size_t want = max_frames * 2U * sizeof(int16_t);
    size_t got = 0U;
    if (i2s_channel_read(s_rx, out, want, &got, timeout_ms) != ESP_OK) {
        return 0U;
    }
    s_bytes_read += (uint32_t)got;
    const size_t frames = got / (2U * sizeof(int16_t));
    s_frames_read += (uint32_t)frames;
    return frames;
}

size_t i2s_in_read_s24(uint8_t *out, size_t max_frames, uint32_t timeout_ms)
{
    if (!s_running || s_rx == NULL || out == NULL || s_bits != 24U || max_frames == 0U) {
        return 0U;
    }
    const size_t want = max_frames * 6U;
    size_t got = 0U;
    if (i2s_channel_read(s_rx, out, want, &got, timeout_ms) != ESP_OK) {
        return 0U;
    }
    s_bytes_read += (uint32_t)got;
    const size_t frames = got / 6U;
    s_frames_read += (uint32_t)frames;
    return frames;
}
