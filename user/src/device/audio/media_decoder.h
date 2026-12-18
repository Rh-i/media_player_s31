/**
 * @file media_decoder.h
 * @brief SD 本地音频解码统一接口：AAC(ADTS) / M4A(MP4 AAC) / WAV / FLAC / MP3。
 *
 * 所有后端统一输出交错立体声、左对齐（left-justified）有符号 32-bit PCM：
 * 16-bit 有效数据位于 31..16，24-bit 有效数据位于 31..8。调用方按输出
 * 目标位深再打包成 S16 或 3 字节 S24 LE。
 */

#ifndef USBPODS_MEDIA_DECODER_H
#define USBPODS_MEDIA_DECODER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MEDIA_FMT_UNKNOWN = 0,
    MEDIA_FMT_AAC_ADTS,
    MEDIA_FMT_WAV,
    MEDIA_FMT_FLAC,
    MEDIA_FMT_MP3,
    MEDIA_FMT_M4A,
} media_fmt_t;

typedef struct media_decoder media_decoder_t;

typedef struct {
    media_fmt_t format;
    uint32_t    sample_rate;      /* 源采样率 Hz；AAC 首帧解码前可能为 0 */
    uint8_t     channels;         /* 输出固定 2（单声道复制为立体声） */
    uint8_t     bits_per_sample;  /* 源位深（AAC/MP3 为 16，WAV/FLAC 实际值） */
    uint64_t    total_frames;     /* 0 = 未知（如 AAC） */
} media_stream_info_t;

const char *media_format_name(media_fmt_t fmt);

/** 打开本地文件。fmt 为 MEDIA_FMT_UNKNOWN 时按扩展名判断。失败返回 NULL。 */
media_decoder_t *media_decoder_open(const char *path, media_fmt_t fmt);

void media_decoder_close(media_decoder_t *dec);

bool media_decoder_get_info(const media_decoder_t *dec, media_stream_info_t *info);

/**
 * 解码最多 max_frames 个立体声帧到 out（int32_t[frames*2]，左对齐）。
 * @return 1 成功（frames_out > 0），0 EOF，<0 错误。
 */
int media_decoder_read_s32(media_decoder_t *dec, int32_t *out, size_t max_frames,
                           size_t *frames_out, media_stream_info_t *info_out);

/** 左对齐 S32 -> 3 字节小端打包 S24（每帧 6 字节）。 */
void media_pcm_s32_to_s24_le(const int32_t *in, uint8_t *out, size_t frames);

/** 左对齐 S32 -> S16（截断，与现有 USB 路径一致）。 */
void media_pcm_s32_to_s16(const int32_t *in, int16_t *out, size_t frames);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_MEDIA_DECODER_H */
