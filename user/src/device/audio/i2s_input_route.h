/**
 * @file i2s_input_route.h
 * @brief 外部 I2S0 输入路由：I2S0 RX -> 有线 I2S1 或蓝牙 A2DP（按所选 sink 二选一）。
 */

#ifndef USBPODS_I2S_INPUT_ROUTE_H
#define USBPODS_I2S_INPUT_ROUTE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 由 i2s_input_task 周期调用；只有 source==I2S 且 playing 时才转发。
 *  返回 true 表示本轮读取/处理了输入数据。 */
bool i2s_input_route_poll(void);

/** 释放本模块启动的 I2S1 输出（音源切换/停止时调用）。 */
void i2s_input_route_release(void);

void i2s_input_route_get_stats(uint32_t *routed_frames, uint32_t *errors);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_I2S_INPUT_ROUTE_H */
