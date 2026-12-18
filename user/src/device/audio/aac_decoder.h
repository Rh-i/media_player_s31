/**
 * @file aac_decoder.h
 * @brief FDK-AAC 解码适配层（ADTS ADTS/.aac，16-bit 立体声交错 PCM）。
 *
 * 与 A2DP 编码器完全分离：每个解码实例持有独立的 HANDLE_AACDECODER，
 * 不共用 handleAAC / codec_fdk_lock()；编码任务（CPU1）与解码任务（CPU0）
 * 可同时运行。调用方负责保证同一实例只在单个任务中使用。
 */

#ifndef USBPODS_AAC_DECODER_H
#define USBPODS_AAC_DECODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct aac_decoder aac_decoder_t;

typedef struct {
    uint32_t sample_rate;      /* 解码输出采样率 Hz */
    uint8_t  channels;         /* 固定 2（单声道复制、多声道下混） */
    uint32_t frame_samples;    /* 每声道帧样点数（AAC-LC 1024/960 等） */
} aac_decoder_info_t;

/* 返回值：>0 解出一帧（1 帧）；0 输入不足需要更多数据；<0 错误。 */
#define AAC_DECODER_FRAME        1
#define AAC_DECODER_NEED_MORE    0
#define AAC_DECODER_ERR_ARG    (-1)
#define AAC_DECODER_ERR_FILL   (-2)
#define AAC_DECODER_ERR_DECODE (-3)
#define AAC_DECODER_ERR_BUFFER (-4)

/** 打开 ADTS AAC 解码器并配置为 2 声道 16-bit 输出。失败返回 NULL。 */
aac_decoder_t *aac_decoder_open(void);

/**
 * 打开 raw MP4（M4A）AAC 解码器：用 AudioSpecificConfig 配置，
 * 每次喂入一个完整 AAC access unit（无 ADTS 同步头）。
 * 失败返回 NULL。
 */
aac_decoder_t *aac_decoder_open_raw(const uint8_t *asc, size_t asc_len);

/** 释放解码器句柄与内部 FDK 内存。 */
void aac_decoder_close(aac_decoder_t *dec);

/**
 * 喂入 ADTS 字节并尝试解出一帧 16-bit 交错立体声 PCM。
 *
 * @param in                 输入字节（调用后即可复用；数据已被复制进解码器）
 * @param in_len             输入长度
 * @param consumed           实际被解码器接收的字节数（<= in_len）；未接收部分需下次再喂
 * @param pcm_out            输出缓冲，最多 max_frames 帧（每帧 2 个 int16 样本交错）
 * @param max_frames         输出缓冲可容纳的每声道帧数（建议 >= 2048）
 * @param frames_out         实际解出的每声道帧数
 * @param info               可选，返回采样率/声道数/帧长
 * @return AAC_DECODER_FRAME / AAC_DECODER_NEED_MORE / 负错误码
 */
int aac_decoder_decode(aac_decoder_t *dec,
                       const uint8_t *in, size_t in_len, size_t *consumed,
                       int16_t *pcm_out, size_t max_frames,
                       size_t *frames_out, aac_decoder_info_t *info);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_AAC_DECODER_H */
