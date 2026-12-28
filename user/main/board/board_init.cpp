/**
 * @file board_init.cpp
 * @brief 宿主板级初始化 — WT0132S31-S1 最终主控板
 */

#include "board/board_init.hpp"

#include "esp_log.h"
#include "sdkconfig.h"

#include "board/board_cfg.hpp"
#include "bsp/board_pins.h"
#include "device/audio/i2s_in.h"
#include "device/audio/i2s_out.h"
#include "device/input/rotary_encoder.h"
#include "device/uart/uart_ext.h"
#include "device/usb/uac2.h"

namespace
{

const char *TAG = "board";

} // namespace

Status board_init(void)
{
  BspLed::Config led_config = {};
  led_config.gpio_num       = BOARD_LED_GPIO;
  led_config.gpio_num_alt   = BOARD_LED_GPIO_ALT;
  led_config.max_leds       = BOARD_LED_COUNT;

  /* LED 只用于状态显示，初始化失败不能阻断 USB 声卡和蓝牙启动。 */
  const Status led_status = bsp_led.init(led_config);
  if (led_status != Status::OK)
  {
    ESP_LOGW(TAG, "WS2812 unavailable on GPIO%d/GPIO%d (status=%d); continuing",
             led_config.gpio_num, led_config.gpio_num_alt,
             static_cast<int>(led_status));
  }
  else
  {
    ESP_LOGI(TAG, "WS2812 ready on GPIO%d + GPIO%d, %u pixel(s) each",
             led_config.gpio_num, led_config.gpio_num_alt,
             static_cast<unsigned>(led_config.max_leds));
  }

  if (usb_device_init() != 0)
  {
    ESP_LOGE(TAG, "USB device init failed");
    return Status::IO_ERROR;
  }

  /* 媒体外设只用于扩展功能；初始化失败不阻断 USB 声卡 → 蓝牙基线。 */
  if (!i2s_in_init())
  {
    ESP_LOGW(TAG, "I2S0 input init failed");
  }
  if (!i2s_out_init())
  {
    ESP_LOGW(TAG, "I2S1 output init failed");
  }
  if (!uart_ext_init(115200U))
  {
    ESP_LOGW(TAG, "UART1 external init failed");
  }
#if (CONFIG_MEDIA_ENC_A_GPIO >= 0) && (CONFIG_MEDIA_ENC_B_GPIO >= 0) && (CONFIG_MEDIA_ENC_S_GPIO >= 0)
  if (!rotary_encoder_init())
  {
    ESP_LOGW(TAG, "rotary encoder init failed");
  }
#endif

  return Status::OK;
}
