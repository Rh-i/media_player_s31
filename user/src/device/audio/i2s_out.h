/**
 * @file i2s_out.h
 * @brief 有线音频输出（I2S1 TX，标准 Philips 模式，16/24-bit 立体声）。
 *
 * 最终主控板 ES8389 引脚（见 bsp/board_pins.h）：
 * MCLK=GPIO15、BCLK=GPIO16、WS/LRCK=GPIO17、DOUT=GPIO18；
 * GPIO19（I2S1_DIN ← ES8389 ASDOUT）预留给后续模拟麦输入。
 * 仅 I2S1 控制器，固定为 master；音量为写入前软件缩放（0..100）。
 */

#ifndef USBPODS_I2S_OUT_H
#define USBPODS_I2S_OUT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool i2s_out_init(void);
bool i2s_out_start(uint32_t rate_hz, uint8_t bits);
void i2s_out_stop(void);
bool i2s_out_is_running(void);

uint32_t i2s_out_rate(void);
uint8_t  i2s_out_bits(void);
uint32_t i2s_out_bytes_written(void);

/** 设置软件音量 0..100（100 = 原始 PCM；0 = 静音）。 */
void i2s_out_set_volume(uint8_t percent);
uint8_t i2s_out_volume(void);

/** 写入交错立体声 16-bit PCM（24-bit 模式下内部扩展为 24-bit）。 */
bool i2s_out_write_s16(const int16_t *pcm, size_t frames, uint32_t timeout_ms);

/** 写入交错立体声 24-bit 打包 PCM（每帧 6 字节，仅 24-bit 模式有效）。 */
bool i2s_out_write_s24(const uint8_t *pcm, size_t frames, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_I2S_OUT_H */
