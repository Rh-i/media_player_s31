/**
 * @file media_player.c
 * @brief SD 本地文件播放：AAC/WAV/FLAC/MP3 -> I2S1（最高 192k/24）和蓝牙 A2DP。
 *
 * 输出策略：
 * - 有线 I2S1：按源采样率/位深直通（<=192k/24；16-bit 源输出 16-bit，>16-bit 输出 24-bit）
 * - 蓝牙：交给 BT 管线按当前 codec 目标采样率/位深重采样和降位深（最高 96k/24）
 * - 源采样率 >192k 目前拒绝播放（FLAC/WAV 常见上限 192k）
 */

#include "device/audio/media_player.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "device/audio/audio_route.h"
#include "device/audio/i2s_in.h"
#include "device/audio/i2s_input_route.h"
#include "device/audio/i2s_out.h"
#include "device/audio/media_decoder.h"
#include "device/bt/btstack_avdtp_source.h"
#include "service/log/usbpods_log.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "media_player";

#define MEDIA_CHUNK_FRAMES  2048U
#define MEDIA_I2S_TIMEOUT_MS 500U
#define MEDIA_CMD_QUEUE_DEPTH 4U

typedef struct {
    uint8_t op;
    char    path[MEDIA_PLAYER_PATH_MAX];
} media_player_cmd_t;

enum {
    MEDIA_CMD_PLAY = 1,
};

static QueueHandle_t       s_cmd_q;
static _Atomic bool        s_active;
static _Atomic bool        s_stop_req;
static portMUX_TYPE        s_stats_mux = portMUX_INITIALIZER_UNLOCKED;
static media_player_stats_t s_stats;

static void *media_alloc(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = malloc(size);
    }
    return p;
}

static void stats_update(bool active, bool playing, bool i2s_running)
{
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    s_stats.active = active;
    s_stats.playing = playing;
    s_stats.i2s_running = i2s_running;
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

static void stats_reset_play(uint8_t format)
{
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    memset(&s_stats, 0, sizeof(s_stats));
    s_stats.active = true;
    s_stats.playing = true;
    s_stats.format = format;
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

static void stats_note_error(bool i2s_fail)
{
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    ++s_stats.errors;
    if (i2s_fail) {
        ++s_stats.i2s_write_fails;
    }
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

static void stats_note_chunk(const media_stream_info_t *info, size_t frames,
                             uint32_t i2s_rate, uint32_t i2s_bits,
                             bool i2s_running, bool bt_ok)
{
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    s_stats.decoded_frames += (uint32_t)frames;
    s_stats.sample_rate = info->sample_rate;
    s_stats.source_bits = info->bits_per_sample;
    s_stats.frame_samples = (uint32_t)frames;
    s_stats.i2s_rate = i2s_rate;
    s_stats.i2s_bits = i2s_bits;
    s_stats.i2s_running = i2s_running;
    if (bt_ok) {
        s_stats.bt_frames += (uint32_t)frames;
    }
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

void media_player_init(void)
{
    memset(&s_stats, 0, sizeof(s_stats));
    atomic_store(&s_active, false);
    atomic_store(&s_stop_req, false);
    if (s_cmd_q == NULL) {
        s_cmd_q = xQueueCreate(MEDIA_CMD_QUEUE_DEPTH, sizeof(media_player_cmd_t));
    }
}

bool media_player_request_play(const char *path)
{
    if (path == NULL || path[0] == '\0' || s_cmd_q == NULL) {
        return false;
    }
    if (strlen(path) >= MEDIA_PLAYER_PATH_MAX) {
        return false;
    }
    bool expected = false;
    if (!atomic_compare_exchange_strong(&s_active, &expected, true)) {
        return false;
    }
    media_player_cmd_t cmd;
    memset(&cmd, 0, sizeof(cmd));
    cmd.op = MEDIA_CMD_PLAY;
    snprintf(cmd.path, sizeof(cmd.path), "%s", path);
    atomic_store(&s_stop_req, false);
    if (xQueueSend(s_cmd_q, &cmd, 0) != pdTRUE) {
        atomic_store(&s_active, false);
        return false;
    }
    return true;
}

bool media_player_request_stop(void)
{
    if (!atomic_load(&s_active)) {
        return false;
    }
    atomic_store(&s_stop_req, true);
    return true;
}

void media_player_get_stats(media_player_stats_t *out)
{
    if (out == NULL) {
        return;
    }
    portENTER_CRITICAL_SAFE(&s_stats_mux);
    *out = s_stats;
    portEXIT_CRITICAL_SAFE(&s_stats_mux);
}

static void media_player_play_path(const char *path)
{
    media_decoder_t *dec = media_decoder_open(path, MEDIA_FMT_UNKNOWN);
    if (dec == NULL) {
        ESP_LOGE(TAG, "open/decode init failed: %s", path);
        ULOG_LITE("MEDIA open failed: %s\n", path);
        stats_note_error(false);
        stats_update(false, false, false);
        return;
    }
    media_stream_info_t info;
    memset(&info, 0, sizeof(info));
    media_decoder_get_info(dec, &info);

    int32_t *pcm_s32 = (int32_t *)media_alloc(sizeof(int32_t) * MEDIA_CHUNK_FRAMES * 2U);
    void *out_buf = media_alloc((size_t)MEDIA_CHUNK_FRAMES * 6U);
    if (pcm_s32 == NULL || out_buf == NULL) {
        ESP_LOGE(TAG, "buffer allocation failed");
        free(pcm_s32);
        free(out_buf);
        media_decoder_close(dec);
        stats_note_error(false);
        stats_update(false, false, false);
        return;
    }

    /* 独占音源：停止 I2S 输入并切换路由到 SD。 */
    audio_route_i2s_set_playing(false);
    i2s_input_route_release();
    if (i2s_in_is_running()) {
        i2s_in_stop();
    }
    audio_route_source_select(AUDIO_ROUTE_SOURCE_SD);
    audio_route_sd_set_playing(true);
    a2dp_source_push_pcm_reset();
    usbpods_source_stream_start();

    stats_reset_play((uint8_t)info.format);
    ESP_LOGI(TAG, "play %s (%s %lu Hz %u-bit)", path,
             media_format_name(info.format),
             (unsigned long)info.sample_rate, (unsigned)info.bits_per_sample);
    ULOG_LITE("MEDIA play %s (%s)\n", path, media_format_name(info.format));

    bool i2s_started = false;
    uint32_t i2s_rate = 0U;
    uint32_t i2s_bits = 0U;
    bool rate_rejected = false;

    while (!atomic_load(&s_stop_req)) {
        size_t frames = 0U;
        media_stream_info_t chunk_info = info;
        const int rc = media_decoder_read_s32(dec, pcm_s32, MEDIA_CHUNK_FRAMES,
                                              &frames, &chunk_info);
        if (rc == 0) {
            break;
        }
        if (rc < 0) {
            stats_note_error(false);
            break;
        }
        if (frames == 0U || chunk_info.sample_rate == 0U) {
            continue;
        }
        info = chunk_info;

        if (info.sample_rate > 192000U) {
            ESP_LOGE(TAG, "source rate %lu > 192000 unsupported",
                     (unsigned long)info.sample_rate);
            stats_note_error(false);
            rate_rejected = true;
            break;
        }
        const uint32_t out_bits = (info.bits_per_sample > 16U) ? 24U : 16U;
        const uint32_t out_rate = info.sample_rate;

        if (!i2s_started || out_rate != i2s_rate || out_bits != i2s_bits) {
            if (i2s_out_start(out_rate, (uint8_t)out_bits)) {
                i2s_started = true;
                i2s_rate = out_rate;
                i2s_bits = out_bits;
            } else {
                i2s_started = false;
                ESP_LOGW(TAG, "i2s start failed at %lu Hz/%lu-bit",
                         (unsigned long)out_rate, (unsigned long)out_bits);
            }
        }

        if (out_bits == 24U) {
            media_pcm_s32_to_s24_le(pcm_s32, (uint8_t *)out_buf, frames);
        } else {
            media_pcm_s32_to_s16(pcm_s32, (int16_t *)out_buf, frames);
        }

        const bool bt_ok = audio_route_bt_push_pcm(out_buf, frames, out_rate, (uint8_t)out_bits);

        if (i2s_started) {
            bool ok;
            if (out_bits == 24U) {
                ok = i2s_out_write_s24((const uint8_t *)out_buf, frames, MEDIA_I2S_TIMEOUT_MS);
            } else {
                ok = i2s_out_write_s16((const int16_t *)out_buf, frames, MEDIA_I2S_TIMEOUT_MS);
            }
            if (!ok) {
                stats_note_error(true);
                i2s_out_stop();
                i2s_started = false;
            }
        } else {
            uint32_t ms = (uint32_t)((frames * 1000U) / out_rate);
            if (ms == 0U) ms = 1U;
            vTaskDelay(pdMS_TO_TICKS(ms));
        }
        stats_note_chunk(&info, frames, i2s_rate, i2s_bits, i2s_started, bt_ok);
    }

    if (rate_rejected) {
        ULOG_LITE("MEDIA source rate rejected: %lu\n", (unsigned long)info.sample_rate);
    }
    if (i2s_started) {
        i2s_out_stop();
    }
    audio_route_sd_set_playing(false);
    if (audio_route_source() == AUDIO_ROUTE_SOURCE_SD) {
        audio_route_source_select(AUDIO_ROUTE_SOURCE_USB);
    }
    a2dp_source_push_pcm_reset();
    media_decoder_close(dec);
    free(pcm_s32);
    free(out_buf);
    stats_update(false, false, false);
    ESP_LOGI(TAG, "playback finished: %s", path);
}

void media_player_worker(void)
{
    for (;;) {
        media_player_cmd_t cmd;
        if (xQueueReceive(s_cmd_q, &cmd, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (cmd.op == MEDIA_CMD_PLAY) {
            media_player_play_path(cmd.path);
            atomic_store(&s_stop_req, false);
            atomic_store(&s_active, false);
        }
    }
}
