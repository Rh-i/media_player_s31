/**
 * @file rotary_encoder.c
 * @brief PCNT 正交编码器 + 按键实现。
 */

#include "device/input/rotary_encoder.h"

#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "rotary_enc";

#ifndef CONFIG_MEDIA_ENC_A_GPIO
#define CONFIG_MEDIA_ENC_A_GPIO 13
#endif
#ifndef CONFIG_MEDIA_ENC_B_GPIO
#define CONFIG_MEDIA_ENC_B_GPIO 14
#endif
#ifndef CONFIG_MEDIA_ENC_S_GPIO
#define CONFIG_MEDIA_ENC_S_GPIO 15
#endif

static pcnt_unit_handle_t s_unit;
static pcnt_channel_handle_t s_chan_a;
static pcnt_channel_handle_t s_chan_b;
static bool s_ready;

bool rotary_encoder_init(void)
{
    if (s_ready) {
        return true;
    }
#if (CONFIG_MEDIA_ENC_A_GPIO < 0) || (CONFIG_MEDIA_ENC_B_GPIO < 0) || (CONFIG_MEDIA_ENC_S_GPIO < 0)
    ESP_LOGI(TAG, "disabled (rotary encoder pins set to -1)");
    return false;
#else
    pcnt_unit_config_t unit_cfg = {
        .high_limit = 30000,
        .low_limit = -30000,
    };
    esp_err_t err = pcnt_new_unit(&unit_cfg, &s_unit);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "pcnt_new_unit failed: %s", esp_err_to_name(err));
        return false;
    }
    pcnt_glitch_filter_config_t filter_cfg = {
        .max_glitch_ns = 1000U,
    };
    (void)pcnt_unit_set_glitch_filter(s_unit, &filter_cfg);

    (void)gpio_pullup_en((gpio_num_t)CONFIG_MEDIA_ENC_A_GPIO);
    (void)gpio_pullup_en((gpio_num_t)CONFIG_MEDIA_ENC_B_GPIO);

    pcnt_chan_config_t chan_a_cfg = {
        .edge_gpio_num = CONFIG_MEDIA_ENC_A_GPIO,
        .level_gpio_num = CONFIG_MEDIA_ENC_B_GPIO,
    };
    err = pcnt_new_channel(s_unit, &chan_a_cfg, &s_chan_a);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "pcnt_new_channel A failed: %s", esp_err_to_name(err));
        return false;
    }
    pcnt_chan_config_t chan_b_cfg = {
        .edge_gpio_num = CONFIG_MEDIA_ENC_B_GPIO,
        .level_gpio_num = CONFIG_MEDIA_ENC_A_GPIO,
    };
    err = pcnt_new_channel(s_unit, &chan_b_cfg, &s_chan_b);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "pcnt_new_channel B failed: %s", esp_err_to_name(err));
        return false;
    }

    (void)pcnt_channel_set_edge_action(s_chan_a,
                                       PCNT_CHANNEL_EDGE_ACTION_DECREASE,
                                       PCNT_CHANNEL_EDGE_ACTION_INCREASE);
    (void)pcnt_channel_set_level_action(s_chan_a,
                                        PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                        PCNT_CHANNEL_LEVEL_ACTION_INVERSE);
    (void)pcnt_channel_set_edge_action(s_chan_b,
                                       PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                       PCNT_CHANNEL_EDGE_ACTION_DECREASE);
    (void)pcnt_channel_set_level_action(s_chan_b,
                                        PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                        PCNT_CHANNEL_LEVEL_ACTION_INVERSE);

    (void)pcnt_unit_enable(s_unit);
    (void)pcnt_unit_clear_count(s_unit);
    (void)pcnt_unit_start(s_unit);

    const gpio_config_t io_cfg = {
        .pin_bit_mask = (1ULL << CONFIG_MEDIA_ENC_S_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&io_cfg);

    s_ready = true;
    ESP_LOGI(TAG, "ready A=%d B=%d S=%d",
             CONFIG_MEDIA_ENC_A_GPIO, CONFIG_MEDIA_ENC_B_GPIO,
             CONFIG_MEDIA_ENC_S_GPIO);
    return true;
#endif
}

bool rotary_encoder_is_ready(void)
{
    return s_ready;
}

int rotary_encoder_poll(int *delta)
{
    if (delta != NULL) {
        *delta = 0;
    }
    if (!s_ready || s_unit == NULL) {
        return 0;
    }
    int count = 0;
    if (pcnt_unit_get_count(s_unit, &count) != ESP_OK) {
        return 0;
    }
    (void)pcnt_unit_clear_count(s_unit);
    if (delta != NULL) {
        *delta = count;
    }
    return count;
}

bool rotary_encoder_pressed(void)
{
    if (!s_ready) {
        return false;
    }
#if (CONFIG_MEDIA_ENC_S_GPIO < 0)
    return false;
#else
    return gpio_get_level((gpio_num_t)CONFIG_MEDIA_ENC_S_GPIO) == 0;
#endif
}

void rotary_encoder_reset(void)
{
    if (s_ready && s_unit != NULL) {
        (void)pcnt_unit_clear_count(s_unit);
    }
}
