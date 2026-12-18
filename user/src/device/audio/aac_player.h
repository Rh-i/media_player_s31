/**
 * @file aac_player.h
 * @brief ADTS AAC 文件播放控制与状态（SDL 卡本地音乐播放）。
 *
 * 实际解码、I2S1 输出和蓝牙 A2DP PCM 投递都在 media_task（CPU0）中执行；
 * 控制台通过 request_play/request_stop/get_stats 与任务交互。
 */

#ifndef USBPODS_AAC_PLAYER_H
#define USBPODS_AAC_PLAYER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AAC_PLAYER_PATH_MAX 160U

typedef struct {
    bool     active;          /* 已请求播放且任务尚未结束 */
    bool     playing;         /* 正在解码/输出 */
    bool     i2s_running;     /* 当前 I2S1 输出状态 */
    uint32_t file_bytes;      /* 已读取的文件字节数 */
    uint32_t decoded_frames;  /* 已解码的每声道总帧数 */
    uint32_t sample_rate;     /* 最近一帧的解码采样率 */
    uint32_t frame_samples;   /* 最近一帧的每声道帧样点数 */
    uint32_t errors;          /* 解码/输出错误总数 */
    uint32_t resyncs;         /* 损坏帧跳过/重同步次数 */
    uint32_t i2s_write_fails; /* I2S 写入失败次数 */
} aac_player_stats_t;

/** 初始化命令队列；在 app_init 中进入任务前调用一次。 */
void aac_player_init(void);

/** 请求播放一个 ADTS 文件；同一时间只接受一个播放请求。 */
bool aac_player_request_play(const char *path);

/** 请求停止当前播放。 */
bool aac_player_request_stop(void);

/** 读取播放状态快照，可从控制台任务调用。 */
void aac_player_get_stats(aac_player_stats_t *out);

/** 媒体任务主循环（由 media_task 调用，不返回）。 */
void aac_player_worker(void);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_AAC_PLAYER_H */
