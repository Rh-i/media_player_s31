/**
 * @file uart_ext.c
 * @brief UART1 外部设备串口实现。
 */

#include "device/uart/uart_ext.h"

#include "driver/uart.h"
#include "esp_log.h"
#include "sdkconfig.h"

static const char *TAG = "uart_ext";

#ifndef CONFIG_MEDIA_UART_EXT_TX_GPIO
#define CONFIG_MEDIA_UART_EXT_TX_GPIO 10
#endif
#ifndef CONFIG_MEDIA_UART_EXT_RX_GPIO
#define CONFIG_MEDIA_UART_EXT_RX_GPIO 11
#endif

static bool s_ready;
static uint32_t s_baud;
static uint32_t s_tx_bytes;
static uint32_t s_rx_bytes;

bool uart_ext_init(uint32_t baud)
{
    if (baud == 0U) {
        baud = 115200U;
    }
    if (s_ready) {
        if (baud == s_baud) {
            return true;
        }
        esp_err_t set_err = uart_set_baudrate(UART_NUM_1, (int)baud);
        if (set_err != ESP_OK) {
            ESP_LOGE(TAG, "set baudrate failed: %s", esp_err_to_name(set_err));
            return false;
        }
        s_baud = baud;
        ESP_LOGI(TAG, "baudrate -> %lu", (unsigned long)baud);
        return true;
    }
    esp_err_t err = uart_driver_install(UART_NUM_1, 1024, 1024, 0, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "driver install failed: %s", esp_err_to_name(err));
        return false;
    }
    const uart_config_t cfg = {
        .baud_rate = (int)baud,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    err = uart_param_config(UART_NUM_1, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "param config failed: %s", esp_err_to_name(err));
        (void)uart_driver_delete(UART_NUM_1);
        return false;
    }
    err = uart_set_pin(UART_NUM_1, CONFIG_MEDIA_UART_EXT_TX_GPIO,
                       CONFIG_MEDIA_UART_EXT_RX_GPIO,
                       UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "set pin failed: %s", esp_err_to_name(err));
        (void)uart_driver_delete(UART_NUM_1);
        return false;
    }
    s_ready = true;
    s_baud = baud;
    ESP_LOGI(TAG, "ready UART1 %lu 8N1 tx=%d rx=%d",
             (unsigned long)baud, CONFIG_MEDIA_UART_EXT_TX_GPIO,
             CONFIG_MEDIA_UART_EXT_RX_GPIO);
    return true;
}

bool uart_ext_is_ready(void)
{
    return s_ready;
}

uint32_t uart_ext_baud(void)
{
    return s_baud;
}

uint32_t uart_ext_tx_bytes(void)
{
    return s_tx_bytes;
}

uint32_t uart_ext_rx_bytes(void)
{
    return s_rx_bytes;
}

int uart_ext_write(const void *data, size_t len)
{
    if (!s_ready || data == NULL || len == 0U) {
        return 0;
    }
    int n = uart_write_bytes(UART_NUM_1, data, len);
    if (n > 0) {
        s_tx_bytes += (uint32_t)n;
    }
    return n;
}

int uart_ext_read(uint8_t *buf, size_t len, uint32_t timeout_ms)
{
    if (!s_ready || buf == NULL || len == 0U) {
        return 0;
    }
    int n = uart_read_bytes(UART_NUM_1, buf, (uint32_t)len,
                            pdMS_TO_TICKS(timeout_ms > 0U ? timeout_ms : 1U));
    if (n > 0) {
        s_rx_bytes += (uint32_t)n;
    }
    return n;
}

bool uart_ext_flush_input(void)
{
    if (!s_ready) {
        return false;
    }
    return uart_flush_input(UART_NUM_1) == ESP_OK;
}
