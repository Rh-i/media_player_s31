/**
 * @file usb_wired_route.h
 * @brief UAC2 USB PCM -> 有线 I2S1 输出路径（ISR 入环，CPU0 轮询转换写出）。
 */

#ifndef USBPODS_USB_WIRED_ROUTE_H
#define USBPODS_USB_WIRED_ROUTE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t in_frames;
    uint32_t out_frames;
    uint32_t drop_frames;
    uint32_t underruns;
    uint32_t errors;
    uint32_t out_rate;
    uint8_t  out_bits;
    bool     active;
} usb_wired_route_stats_t;

void usb_wired_route_init(void);

/** 清空环形缓冲并释放本路径启动的 I2S1 输出（路由切换时调用）。 */
void usb_wired_route_clear(void);

/** USB ISR 回调调用：仅做有界拷贝入环，不重采样、不写 I2S。 */
void usb_wired_route_push_s16(const int16_t *pcm, size_t frames);
void usb_wired_route_push_s24(const uint8_t *pcm, size_t frames);

/** CPU0 路由任务轮询：取环、重采样/位深转换、写 I2S1；写出数据返回 true。 */
bool usb_wired_route_poll(void);

void usb_wired_route_get_stats(usb_wired_route_stats_t *out);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_USB_WIRED_ROUTE_H */
