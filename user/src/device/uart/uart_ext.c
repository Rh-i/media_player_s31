/**
 * @file uart_ext.c
 * @brief UART1 外部设备串口实现。
 */

#include "device/uart/uart_ext.h"

#include <stdio.h>
#include <string.h>

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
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

int uart_ext_write_line(const char *line)
{
    if (!s_ready || line == NULL) {
        return -1;
    }
    const size_t len = strlen(line);
    int n = uart_ext_write(line, len);
    if (n < 0) {
        return -1;
    }
    int m = uart_ext_write("\n", 1U);
    if (m < 0) {
        return -1;
    }
    return n + m;
}

int uart_ext_read_line(char *out, size_t out_len, uint32_t timeout_ms)
{
    if (!s_ready || out == NULL || out_len == 0U) {
        return -1;
    }
    size_t pos = 0U;
    const TickType_t start = xTaskGetTickCount();
    const TickType_t timeout_ticks = pdMS_TO_TICKS(timeout_ms > 0U ? timeout_ms : 1U);
    while (1) {
        const TickType_t elapsed = xTaskGetTickCount() - start;
        if (elapsed >= timeout_ticks) {
            out[pos] = '\0';
            return pos > 0U ? 1 : 0;
        }
        const uint32_t remain_ms = (uint32_t)((timeout_ticks - elapsed) * portTICK_PERIOD_MS);
        uint8_t ch = 0U;
        int n = uart_ext_read(&ch, 1U, remain_ms);
        if (n <= 0) {
            out[pos] = '\0';
            return pos > 0U ? 1 : 0;
        }
        if (ch == '\r') {
            continue;
        }
        if (ch == '\n') {
            out[pos] = '\0';
            return 1;
        }
        if (pos + 1U < out_len) {
            out[pos++] = (char)ch;
        }
    }
}

bool uart_ext_request_i2s_format(uint32_t rate, uint8_t bits, const char *esp_role,
                                 uint32_t timeout_ms, char *reply, size_t reply_len)
{
    if (!s_ready || rate == 0U || (bits != 16U && bits != 24U) ||
        esp_role == NULL || (strcmp(esp_role, "master") != 0 && strcmp(esp_role, "slave") != 0)) {
        return false;
    }
    if (timeout_ms == 0U) {
        timeout_ms = 800U;
    }
    char cmd[80];
    snprintf(cmd, sizeof(cmd), "SET I2S RATE %lu BITS %u ROLE %s",
             (unsigned long)rate, (unsigned)bits, esp_role);
    (void)uart_ext_flush_input();
    if (uart_ext_write_line(cmd) < 0) {
        return false;
    }
    const TickType_t start = xTaskGetTickCount();
    const TickType_t timeout_ticks = pdMS_TO_TICKS(timeout_ms);
    char line[96];
    while ((xTaskGetTickCount() - start) < timeout_ticks) {
        const TickType_t elapsed = xTaskGetTickCount() - start;
        const uint32_t remain_ms = (uint32_t)((timeout_ticks - elapsed) * portTICK_PERIOD_MS);
        int rc = uart_ext_read_line(line, sizeof(line), remain_ms);
        if (rc <= 0) {
            continue;
        }
        if (reply != NULL && reply_len > 0U) {
            snprintf(reply, reply_len, "%s", line);
        }
        if (strncmp(line, "OK", 2) == 0 || strncmp(line, "+OK", 3) == 0) {
            return true;
        }
        if (strncmp(line, "ERR", 3) == 0 || strncmp(line, "-ERR", 4) == 0) {
            return false;
        }
    }
    if (reply != NULL && reply_len > 0U) {
        snprintf(reply, reply_len, "timeout");
    }
    return false;
}
