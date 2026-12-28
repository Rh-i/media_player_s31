/**
 * @file rotary_encoder.h
 * @brief 拨轮/旋钮编码器（PCNT 正交 A/B + 按键 GPIO）。
 *
 * 最终主控板引脚（见 bsp/board_pins.h）：ENCA=GPIO57、ENCB=GPIO55、
 * ENCS=GPIO56（按键低有效，内部上拉）。
 */

#ifndef USBPODS_ROTARY_ENCODER_H
#define USBPODS_ROTARY_ENCODER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool rotary_encoder_init(void);
bool rotary_encoder_is_ready(void);

/** 读取并清零自上次 poll 以来的旋转计数（左/右方向由接线决定）。 */
int rotary_encoder_poll(int *delta);

/** 按键当前是否按下（原始电平，低有效）。 */
bool rotary_encoder_pressed(void);

/** 重置计数器。 */
void rotary_encoder_reset(void);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_ROTARY_ENCODER_H */
