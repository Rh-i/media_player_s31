/**
 * @file i2s_in.h
 * @brief 外部 I2S 输入（I2S0 RX，标准 Philips 模式，16/24-bit 立体声）。
 *
 * 最终主控板 SH1.0-10P 引脚（见 bsp/board_pins.h）：
 * DIN=GPIO49、WS=GPIO50、BCLK=GPIO51、MCLK=GPIO52；
 * 角色（master/slave）可运行时配置，最高 192 kHz / 24-bit；
 * MCLK 仅在 master 角色驱动，slave 角色留给外部时钟源。
 * 仅 I2S0 控制器；24-bit 数据按 3 字节/样点打包（S31 IDF 约定）。
 */

#ifndef USBPODS_I2S_IN_H
#define USBPODS_I2S_IN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    I2S_IN_ROLE_MASTER = 0,
    I2S_IN_ROLE_SLAVE = 1,
} i2s_in_role_t;

/** 初始化 I2S0 RX 通道（默认不启动）。 */
bool i2s_in_init(void);

/** 按给定格式与角色启动（会按需要重建通道；重复调用可改率/改角色）。 */
bool i2s_in_start(uint32_t rate_hz, uint8_t bits, i2s_in_role_t role);

void i2s_in_stop(void);
bool i2s_in_is_running(void);

uint32_t i2s_in_rate(void);
uint8_t  i2s_in_bits(void);
i2s_in_role_t i2s_in_role(void);
uint32_t i2s_in_bytes_read(void);
uint32_t i2s_in_frames_read(void);

/** 16-bit 模式：读取交错立体声 int16 帧，返回实际每声道帧数。 */
size_t i2s_in_read(int16_t *out, size_t max_frames, uint32_t timeout_ms);

/** 24-bit 模式：读取交错立体声 24-bit 打包帧（每帧 6 字节），返回帧数。 */
size_t i2s_in_read_s24(uint8_t *out, size_t max_frames, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_I2S_IN_H */
