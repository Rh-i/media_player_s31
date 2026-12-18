/**
 * @file aac_player.c
 * @brief ADTS AAC 文件播放实现。
 *
 * 数据流：SD/FATFS 文件 -> aac_decoder (FDK-AAC) -> 16-bit 立体声 PCM
 *        -> I2S1 有线输出 + audio_route -> 蓝牙 A2DP。
 * 默认输出到两条路径；蓝牙只在当前路由为 SD -> BT 且 A2DP 已 streaming 时消费。
 */

#include "device/audio/aac_player.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "device/audio/aac_decoder.h"
#include "device/audio/audio_route.h"
#include "device/audio/i2s_out.h"
#include "device/bt/btstack_avdtp_source.h"
#include "service/log/usbpods_log.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "aac_player";

#define AAC_FILE_BUF_SIZE   8192U
#define AAC_PCM_MAX_FRAMES  2048U
#define AAC_I2S_TIMEOUT_MS  100U
#define AAC_CMD_QUEUE_DEPTH 4U
#define AAC_REOPEN_ERRORS   4U

typedef struct {
    uint8_t op;
    char    path[AAC_PLAYER_PATH_MAX];
} aac_player_cmd_t;

enum {
    AAC_CMD_PLAY = 1,
    AAC_CMD_STOP,
};

static QueueHandle_t      s_cmd_q;
static _Atomic bool       s_active;
static _Atomic bool       s_stop_req;
static portMUX_TYPE       s_stats_mux = portMUX_INITIALIZER_UNLOCKED;
static aac_player_stats_t s_stats;

static void *aac_alloc(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = malloc(size);
    }
    return p;
}

static void stats_update_playing(bool active, bool playing, bool i2s_running)
{
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    s_stats.active      = active;
    s_stats.playing     = playing;
    s_stats.i2s_running = i2s_running;
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

static void stats_reset_play(void)
{
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    s_stats.active          = true;
    s_stats.playing         = true;
    s_stats.i2s_running     = false;
    s_stats.file_bytes      = 0U;
    s_stats.decoded_frames  = 0U;
    s_stats.sample_rate     = 0U;
    s_stats.frame_samples   = 0U;
    s_stats.errors          = 0U;
    s_stats.resyncs         = 0U;
    s_stats.i2s_write_fails = 0U;
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

static void stats_note_frame(const int16_t *pcm, size_t frames,
                             const aac_decoder_info_t *info,
                             bool i2s_running)
{
    (void)pcm;
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    s_stats.decoded_frames += (uint32_t)frames;
    s_stats.sample_rate    = info->sample_rate;
    s_stats.frame_samples  = info->frame_samples;
    s_stats.i2s_running    = i2s_running;
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

static void stats_note_error(bool resync, bool i2s_fail)
{
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    ++s_stats.errors;
    if (resync) {
        ++s_stats.resyncs;
    }
    if (i2s_fail) {
        ++s_stats.i2s_write_fails;
    }
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

void aac_player_init(void)
{
    memset(&s_stats, 0, sizeof(s_stats));
    atomic_store(&s_active, false);
    atomic_store(&s_stop_req, false);
    if (s_cmd_q == NULL) {
        s_cmd_q = xQueueCreate(AAC_CMD_QUEUE_DEPTH, sizeof(aac_player_cmd_t));
    }
}

bool aac_player_request_play(const char *path)
{
    if (path == NULL || path[0] == '\0' || s_cmd_q == NULL) {
        return false;
    }
    if (strlen(path) >= AAC_PLAYER_PATH_MAX) {
        return false;
    }
    bool expected = false;
    if (!atomic_compare_exchange_strong(&s_active, &expected, true)) {
        return false;
    }
    aac_player_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.op = AAC_CMD_PLAY;
    snprintf(cmd.path, sizeof(cmd.path), "%s", path);
    atomic_store(&s_stop_req, false);
    if (xQueueSend(s_cmd_q, &cmd, 0) != pdTRUE) {
        atomic_store(&s_active, false);
        return false;
    }
    return true;
}

bool aac_player_request_stop(void)
{
    if (!atomic_load(&s_active)) {
        return false;
    }
    atomic_store(&s_stop_req, true);
    return true;
}

void aac_player_get_stats(aac_player_stats_t *out)
{
    if (out == NULL) {
        return;
    }
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    *out = s_stats;
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

/* 跳过输入缓冲中下一个 ADTS 同步字 0xFFF；返回消耗掉的字节数。 */
static size_t adts_skip_to_sync(const uint8_t *buf, size_t len)
{
    if (len <= 1U) {
        return len;
    }
    size_t i = 1U;
    while (i + 1U < len) {
        if (buf[i] == 0xFFU && (buf[i + 1U] & 0xF6U) == 0xF0U) {
            return i;
        }
        ++i;
    }
    return len - 1U;   /* 保留最后一个字节，等待下一段数据组成同步字 */
}

static void aac_player_play_path(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        ESP_LOGE(TAG, "open failed: %s", path);
        ULOG_LITE("AAC open failed: %s\n", path);
        stats_note_error(false, false);
        stats_update_playing(false, false, false);
        return;
    }

    aac_decoder_t *dec = aac_decoder_open();
    if (dec == NULL) {
        ESP_LOGE(TAG, "decoder open failed");
        ULOG_LITE("AAC decoder open failed\n");
        fclose(f);
        stats_note_error(false, false);
        stats_update_playing(false, false, false);
        return;
    }

    uint8_t *in_buf = (uint8_t *)aac_alloc(AAC_FILE_BUF_SIZE);
    int16_t *pcm_buf = (int16_t *)aac_alloc((size_t)AAC_PCM_MAX_FRAMES * 2U * sizeof(int16_t));
    if (in_buf == NULL || pcm_buf == NULL) {
        ESP_LOGE(TAG, "buffer allocation failed");
        free(in_buf);
        free(pcm_buf);
        aac_decoder_close(dec);
        fclose(f);
        stats_note_error(false, false);
        stats_update_playing(false, false, false);
        return;
    }

    stats_reset_play();
    audio_route_source_select(AUDIO_ROUTE_SOURCE_SD);
    audio_route_sd_set_playing(true);
    usbpods_source_stream_start();

    ESP_LOGI(TAG, "play %s", path);
    ULOG_LITE("AAC play %s\n", path);

    size_t   in_len = 0U;
    bool     eof = false;
    uint32_t i2s_rate = 0U;
    bool     i2s_started = false;
    uint32_t consecutive_errors = 0U;

    while (!eof || in_len > 0U) {
        if (atomic_load(&s_stop_req)) {
            break;
        }

        /* 尽量把输入缓冲填满；DECODE 返回 NEED_MORE 时下一轮继续读。 */
        if (!eof && in_len < AAC_FILE_BUF_SIZE) {
            const size_t want = AAC_FILE_BUF_SIZE - in_len;
            const size_t got = fread(in_buf + in_len, 1U, want, f);
            if (got > 0U) {
                portENTER_CRITICAL_SAFE(&s_stats_mux);
                s_stats.file_bytes += (uint32_t)got;
                portEXIT_CRITICAL_SAFE(&s_stats_mux);
                in_len += got;
            } else {
                eof = true;
            }
        }

        if (in_len == 0U) {
            if (eof) {
                break;
            }
            continue;
        }

        size_t consumed = 0U;
        size_t frames = 0U;
        aac_decoder_info_t info;
        memset(&info, 0, sizeof(info));
        const int rc = aac_decoder_decode(dec, in_buf, in_len, &consumed,
                                          pcm_buf, AAC_PCM_MAX_FRAMES,
                                          &frames, &info);
        if (consumed > in_len) {
            consumed = in_len;
        }
        if (consumed > 0U) {
            if (consumed < in_len) {
                memmove(in_buf, in_buf + consumed, in_len - consumed);
            }
            in_len -= consumed;
        }

        if (rc == AAC_DECODER_FRAME && frames > 0U) {
            consecutive_errors = 0U;
            if (info.sample_rate == 0U) {
                continue;
            }
            if (!i2s_started || info.sample_rate != i2s_rate) {
                if (i2s_out_start(info.sample_rate, 16U)) {
                    i2s_started = true;
                    i2s_rate = info.sample_rate;
                } else {
                    i2s_started = false;
                    i2s_rate = 0U;
                    ESP_LOGW(TAG, "i2s start failed at %lu Hz",
                             (unsigned long)info.sample_rate);
                }
            }

            audio_route_bt_push_pcm_s16(pcm_buf, frames, info.sample_rate);

            if (i2s_started) {
                if (!i2s_out_write_s16(pcm_buf, frames, AAC_I2S_TIMEOUT_MS)) {
                    stats_note_error(false, true);
                    i2s_started = false;
                }
            } else {
                /* 没有 I2S 时仍按音频时长节拍播放，避免 BT 路径灌包过快。 */
                uint32_t ms = (uint32_t)((frames * 1000U) / info.sample_rate);
                if (ms == 0U) {
                    ms = 1U;
                }
                vTaskDelay(pdMS_TO_TICKS(ms));
            }
            stats_note_frame(pcm_buf, frames, &info, i2s_started);
            continue;
        }

        if (rc == AAC_DECODER_NEED_MORE) {
            if (eof) {
                break;
            }
            if (in_len >= AAC_FILE_BUF_SIZE) {
                /* 解码器内部无法再接收且缓冲区已满：丢掉一个字节寻找同步。 */
                const size_t skip = adts_skip_to_sync(in_buf, in_len);
                memmove(in_buf, in_buf + skip, in_len - skip);
                in_len -= skip;
                stats_note_error(true, false);
                continue;
            }
            continue;
        }

        /* 任意解码/FILL 错误：跳过坏数据并统计，连续失败时重开 decoder。 */
        stats_note_error(true, false);
        ++consecutive_errors;
        if (in_len > 0U) {
            size_t skip = adts_skip_to_sync(in_buf, in_len);
            if (skip == 0U) {
                skip = 1U;
            }
            memmove(in_buf, in_buf + skip, in_len - skip);
            in_len -= skip;
        }
        if (consecutive_errors >= AAC_REOPEN_ERRORS) {
            aac_decoder_close(dec);
            dec = aac_decoder_open();
            consecutive_errors = 0U;
            if (dec == NULL) {
                ESP_LOGE(TAG, "decoder reopen failed");
                break;
            }
        }
    }

    if (atomic_load(&s_stop_req)) {
        ULOG_LITE("AAC stop requested\n");
    }
    if (i2s_started) {
        i2s_out_stop();
    }
    audio_route_sd_set_playing(false);
    if (audio_route_source() == AUDIO_ROUTE_SOURCE_SD) {
        audio_route_source_select(AUDIO_ROUTE_SOURCE_USB);
    }
    aac_decoder_close(dec);
    fclose(f);
    free(in_buf);
    free(pcm_buf);
    stats_update_playing(false, false, false);
    ESP_LOGI(TAG, "playback finished");
}

void aac_player_worker(void)
{
    for (;;) {
        aac_player_cmd_t cmd;
        if (xQueueReceive(s_cmd_q, &cmd, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (cmd.op == AAC_CMD_PLAY) {
            aac_player_play_path(cmd.path);
            atomic_store(&s_stop_req, false);
            atomic_store(&s_active, false);
        }
    }
}
