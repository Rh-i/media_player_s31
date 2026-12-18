/**
 * @file uart_ext.h
 * @brief 外部设备串口（UART1，默认 TX=IO10 / RX=IO11，115200 8N1）。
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

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_UART_EXT_H */
