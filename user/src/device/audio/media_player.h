/**
 * @file media_player.h
 * @brief SD 卡本地音乐播放控制与状态（AAC/M4A/WAV/FLAC/MP3）。
 *
 * SD 解码与蓝牙 A2DP PCM 投递在 media_task（CPU0）执行；有线 I2S1 输出经
 * PSRAM 环形缓冲由独立 CPU1 写出任务按实时速率发送，吸收 FLAC 整帧解码突发。
 * 控制台/WebUI 通过 request_play/request_stop/get_stats 与任务交互。
 */

#ifndef USBPODS_MEDIA_PLAYER_H
#define USBPODS_MEDIA_PLAYER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MEDIA_PLAYER_PATH_MAX 160U

typedef struct {
    bool     active;          /* 已请求播放且任务尚未结束 */
    bool     playing;         /* 正在解码/输出 */
    bool     i2s_running;     /* 当前 I2S1 有线输出状态 */
    uint8_t  format;          /* media_fmt_t */
    uint32_t file_bytes;      /* 保留统计字段 */
    uint32_t decoded_frames;  /* 已解码的每声道总帧数 */
    uint32_t sample_rate;     /* 最近一次解码的源采样率 */
    uint32_t source_bits;     /* 源位深（16/24） */
    uint32_t frame_samples;   /* 最近一次读取的每声道帧数 */
    uint32_t i2s_rate;        /* I2S1 输出采样率 */
    uint32_t i2s_bits;        /* I2S1 输出位深 */
    uint32_t errors;          /* 解码/打开错误总数 */
    uint32_t resyncs;         /* 保留统计字段 */
    uint32_t i2s_write_fails; /* I2S 写入失败次数 */
    uint32_t bt_frames;       /* 已推给蓝牙的帧数 */
} media_player_stats_t;

void media_player_init(void);
bool media_player_request_play(const char *path);
bool media_player_request_stop(void);
void media_player_get_stats(media_player_stats_t *out);
void media_player_worker(void);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_MEDIA_PLAYER_H */
