/**
 * @file rotary_encoder.h
 * @brief 旋钮编码器（PCNT 正交 A/B + 按键 GPIO，开发板测试用）。
 *
 * 默认引脚来自 Kconfig：A=IO13, B=IO14, S=IO15（按键低有效，内部上拉）。
 * 未来带屏副机的 TCA9555 编码器后端可复用同一事件接口。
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
