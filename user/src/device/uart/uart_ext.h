/**
 * @file uart_ext.h
 * @brief 外部设备串口（UART1，最终板 SH1.0-10P：TX=GPIO53 / RX=GPIO54，115200 8N1）。
 */

#ifndef USBPODS_UART_EXT_H
#define USBPODS_UART_EXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool uart_ext_init(uint32_t baud);
bool uart_ext_is_ready(void);
uint32_t uart_ext_baud(void);
uint32_t uart_ext_tx_bytes(void);
uint32_t uart_ext_rx_bytes(void);
int uart_ext_write(const void *data, size_t len);
int uart_ext_read(uint8_t *buf, size_t len, uint32_t timeout_ms);
bool uart_ext_flush_input(void);
int uart_ext_write_line(const char *line);
int uart_ext_read_line(char *out, size_t out_len, uint32_t timeout_ms);
/** 向外部 I2S 源发送 `SET I2S RATE <rate> BITS <bits> ROLE <esp_role>` 并等待 OK/ERR 行。 */
bool uart_ext_request_i2s_format(uint32_t rate, uint8_t bits, const char *esp_role,
                                 uint32_t timeout_ms, char *reply, size_t reply_len);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_UART_EXT_H */
