/**
 * @file media_m4a.h
 * @brief 最小 MP4/M4A（ISO BMFF）AAC 音轨解复用器。
 *
 * 仅支持非 fragmented 的 mp4a/AAC 音轨（AudioSpecificConfig 来自 esds），
 * 按 stsc/stsz/stco|co64 迭代读取每个 AAC access unit。ALAC/加密/损坏文件
 * 返回 NULL/错误。
 */

#ifndef USBPODS_MEDIA_M4A_H
#define USBPODS_MEDIA_M4A_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct media_m4a media_m4a_t;

typedef struct {
    uint32_t sample_rate;
    uint8_t  channels;
    uint32_t sample_count;
    uint8_t  asc[64];
    size_t   asc_len;
} media_m4a_info_t;

media_m4a_t *media_m4a_open(const char *path);
void media_m4a_close(media_m4a_t *m);
bool media_m4a_get_info(const media_m4a_t *m, media_m4a_info_t *info);

/**
 * 读取下一个 AAC access unit（raw，不含 ADTS 头）。
 * @return 1 成功，0 EOF，<0 错误（越界/IO/样本过大）。
 */
int media_m4a_read_frame(media_m4a_t *m, uint8_t *buf, size_t cap, size_t *len_out);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_MEDIA_M4A_H */
