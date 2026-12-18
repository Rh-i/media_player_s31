/**
 * @file pcm_resample.h
 * @brief 有状态立体声 PCM 重采样与位深转换（有线输出用）。
 *
 * 输入/输出支持 S16（int16_t 交错）和 24-bit 小端 3 字节打包（每帧 6 字节）。
 * 采样率转换使用 Q16 线性插值，跨 chunk 保持相位与上一帧。
 * 采样率策略（只降不升等）由调用方（audio_route）负责；本模块只执行转换。
 */

#ifndef USBPODS_PCM_RESAMPLE_H
#define USBPODS_PCM_RESAMPLE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool     have_prev;
    int32_t  prev[2];       /* 左对齐 32-bit（16-bit 在 31..16，24-bit 在 31..8） */
    uint32_t phase;         /* Q16 相位 [0, 65536) */
    uint32_t step;          /* Q16 源帧/输出帧 */
    uint32_t in_rate;
    uint32_t out_rate;
    uint8_t  in_bits;
    uint8_t  out_bits;
} pcm_resampler_t;

/** 重置重采样状态；切换到新音源时调用。 */
void pcm_resampler_reset(pcm_resampler_t *r);

/** 给定输入帧数/采样率时，输出所需的最大帧数（含边界余量）。 */
size_t pcm_resampler_out_cap(size_t in_frames, uint32_t in_rate, uint32_t out_rate);

/**
 * 处理交错立体声 PCM。
 *
 * @param in_bits  16 或 24（24-bit 输入为每样本 3 字节小端打包）
 * @param out_bits 16 或 24（24-bit 输出为每样本 3 字节小端打包）
 * @param out_cap  输出缓冲可容纳帧数
 * @return 写入的输出帧数（输出缓冲容量不足时最多写到 out_cap，调用方应按
 *         pcm_resampler_out_cap() 分配足够空间）
 */
size_t pcm_resampler_process(pcm_resampler_t *r,
                             const void *in, size_t in_frames, uint8_t in_bits,
                             uint32_t in_rate, uint32_t out_rate,
                             void *out, uint8_t out_bits, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_PCM_RESAMPLE_H */
