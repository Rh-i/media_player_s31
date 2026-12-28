/**
 * @file media_player.c
 * @brief SD 本地文件播放：AAC(ADTS)/M4A/WAV/FLAC/MP3 -> 所选 sink（I2S1 或蓝牙）。
 *
 * 输出策略（由 audio_route 独占 sink 门控）：
 * - 有线 I2S1：按 audio_route 有线目标格式重采样/转换；目标采样率 > 输入时无效/静音（不升采样）；位深 24→16 降、16→24 填充；最高 192k/24
 * - 蓝牙：交给 BT 管线按当前 codec 目标格式处理；只降不升，唯一例外 44.1k→48k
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
#include "device/audio/pcm_resample.h"
#include "device/audio/usb_wired_route.h"
#include "device/bt/btstack_avdtp_source.h"
#include "service/log/usbpods_log.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

static const char *TAG = "media_player";

#define MEDIA_CHUNK_FRAMES  240U
#define MEDIA_OUT_CAP_FRAMES 512U
#define MEDIA_I2S_TIMEOUT_MS 500U
#define MEDIA_CMD_QUEUE_DEPTH 4U

/* 有线输出解耦环：SD 解码（尤其 24-bit FLAC 整帧解码可达数十毫秒）
 * 与 I2S1 实时写出分离，环放在 PSRAM，避免解码突发导致 DMA 欠载。 */
#define WIRED_RING_BYTES      (512U * 1024U)
#define WIRED_CHUNK_FRAMES    240U
#define WIRED_WRITE_TIMEOUT_MS 50U
#define WIRED_WRITER_STACK    4096U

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
static StreamBufferHandle_t s_wired_sb;

typedef struct {
    bool     started;
    int64_t  start_us;
    int64_t  lead_us;      /* 提前量：BT 输出预填 slot 缓冲，吸收解码/SD I/O 抖动 */
    uint64_t elapsed_us;
    uint64_t frac;
} media_pace_t;

/* 解码/打包/重采样的 3 个小工作缓冲（合计约 6.4 KiB）每个 chunk 都要反复
   读写，优先放内部 RAM；播放结束后释放。内部分配失败再回退 PSRAM。 */
static void *media_alloc(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (p == NULL) {
        p = malloc(size);
    }
    return p;
}

/* 非阻塞输出（蓝牙/无效有线目标）按源采样率绝对时间节拍：
   以开始播放时间为锚点累计帧时长，睡眠剩余时间，避免把解码耗时叠加上去
   导致整体变慢；44.1k 等非整数 ms 块也不会累计漂移。 */
static void media_pace(media_pace_t *p, size_t frames, uint32_t rate)
{
    if (p == NULL || rate == 0U || frames == 0U) {
        return;
    }
    if (!p->started) {
        p->started = true;
        p->start_us = esp_timer_get_time();
        p->elapsed_us = 0U;
        p->frac = 0U;
    }
    const uint64_t num = (uint64_t)frames * 1000000ULL + p->frac;
    p->elapsed_us += num / rate;
    p->frac = num % rate;
    const int64_t deadline = p->start_us + (int64_t)p->elapsed_us - p->lead_us;
    const int64_t now = esp_timer_get_time();
    int64_t remain = deadline - now;
    if (remain >= 1000) {
        vTaskDelay(pdMS_TO_TICKS((uint32_t)(remain / 1000)));
    }
}

static void media_pace_set_lead(media_pace_t *p, int64_t lead_us)
{
    if (p == NULL || p->lead_us == lead_us) {
        return;
    }
    memset(p, 0, sizeof(*p));
    p->lead_us = lead_us;
}

typedef struct {
    StreamBufferHandle_t sb;
    TaskHandle_t         task;
    uint8_t              bits;
    size_t               frame_bytes;
    size_t               chunk_bytes;
    uint8_t              buf[WIRED_CHUNK_FRAMES * 6U];
    _Atomic bool         abort;
    _Atomic bool         eof;
    _Atomic bool         done;
    _Atomic bool         failed;
    _Atomic uint32_t     written_frames;
    bool                 active;
} wired_writer_ctx_t;

static void wired_ring_ensure(void)
{
    if (s_wired_sb != NULL) {
        return;
    }
    s_wired_sb = xStreamBufferCreateWithCaps(WIRED_RING_BYTES, 1U,
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (s_wired_sb == NULL) {
        ESP_LOGW(TAG, "wired PCM ring alloc failed; using synchronous I2S writes");
    }
}

static void wired_writer_task(void *arg)
{
    wired_writer_ctx_t *ctx = (wired_writer_ctx_t *)arg;
    size_t have = 0U;

    while (!atomic_load(&ctx->abort)) {
        const bool eof = atomic_load(&ctx->eof);
        if (eof && have < ctx->frame_bytes && xStreamBufferIsEmpty(ctx->sb)) {
            break;
        }
        const TickType_t wait = eof ? pdMS_TO_TICKS(5) : pdMS_TO_TICKS(20);
        const size_t want = ctx->chunk_bytes - have;
        const size_t got = xStreamBufferReceive(ctx->sb, ctx->buf + have,
                                                want, wait);
        have += got;
        if (atomic_load(&ctx->abort)) {
            break;
        }
        if (have < ctx->frame_bytes) {
            if (eof && xStreamBufferIsEmpty(ctx->sb)) {
                break;
            }
            continue;
        }
        if (got > 0U && have < ctx->chunk_bytes && !eof) {
            /* 环里数据暂时不足一个完整块时继续等下一批，避免拆成过小块。 */
            continue;
        }
        size_t frames = have / ctx->frame_bytes;
        if (frames > WIRED_CHUNK_FRAMES) {
            frames = WIRED_CHUNK_FRAMES;
        }
        if (frames == 0U) {
            continue;
        }
        bool ok;
        if (ctx->bits == 24U) {
            ok = i2s_out_write_s24(ctx->buf, frames, WIRED_WRITE_TIMEOUT_MS);
        } else {
            ok = i2s_out_write_s16((const int16_t *)(const void *)ctx->buf,
                                   frames, WIRED_WRITE_TIMEOUT_MS);
        }
        if (!ok) {
            atomic_store(&ctx->failed, true);
            break;
        }
        atomic_fetch_add(&ctx->written_frames, (uint32_t)frames);
        const size_t used = frames * ctx->frame_bytes;
        if (used < have) {
            memmove(ctx->buf, ctx->buf + used, have - used);
        }
        have -= used;
    }
    atomic_store(&ctx->done, true);
    vTaskDelete(NULL);
}

static bool wired_writer_start(wired_writer_ctx_t *ctx, uint8_t bits)
{
    wired_ring_ensure();
    if (s_wired_sb == NULL) {
        return false;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->sb = s_wired_sb;
    ctx->bits = bits;
    ctx->frame_bytes = (bits == 24U) ? 6U : 4U;
    ctx->chunk_bytes = ctx->frame_bytes * WIRED_CHUNK_FRAMES;
    (void)xStreamBufferReset(s_wired_sb);
    if (xTaskCreatePinnedToCore(wired_writer_task, "media_i2s",
                                WIRED_WRITER_STACK, ctx, 4, &ctx->task, 1) != pdPASS) {
        ESP_LOGW(TAG, "create wired writer task failed; using synchronous I2S writes");
        ctx->task = NULL;
        return false;
    }
    ctx->active = true;
    return true;
}

static void wired_writer_stop(wired_writer_ctx_t *ctx, bool drain)
{
    if (ctx == NULL || !ctx->active) {
        return;
    }
    if (drain) {
        atomic_store(&ctx->eof, true);
    } else {
        atomic_store(&ctx->abort, true);
    }
    while (!atomic_load(&ctx->done)) {
        if (drain && (atomic_load(&s_stop_req) ||
                      audio_route_sink() != AUDIO_ROUTE_SINK_WIRED)) {
            atomic_store(&ctx->abort, true);
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    ctx->active = false;
}

static bool wired_writer_push(wired_writer_ctx_t *ctx, const void *data,
                              size_t frames, uint32_t gen_start)
{
    if (ctx == NULL || !ctx->active || data == NULL || frames == 0U) {
        return false;
    }
    const uint8_t *src = (const uint8_t *)data;
    const size_t total = frames * ctx->frame_bytes;
    size_t off = 0U;
    while (off < total) {
        if (atomic_load(&ctx->abort) || atomic_load(&ctx->failed) ||
            atomic_load(&s_stop_req) ||
            audio_route_generation() != gen_start ||
            audio_route_source() != AUDIO_ROUTE_SOURCE_SD ||
            audio_route_sink() != AUDIO_ROUTE_SINK_WIRED) {
            return false;
        }
        const size_t n = xStreamBufferSend(ctx->sb, src + off, total - off,
                                           pdMS_TO_TICKS(20));
        if (n == 0U) {
            continue;
        }
        off += n;
    }
    return true;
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
    wired_ring_ensure();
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
    uint8_t *src_buf = (uint8_t *)media_alloc((size_t)MEDIA_CHUNK_FRAMES * 6U);
    uint8_t *out_buf = (uint8_t *)media_alloc((size_t)MEDIA_OUT_CAP_FRAMES * 6U);
    if (pcm_s32 == NULL || src_buf == NULL || out_buf == NULL) {
        ESP_LOGE(TAG, "buffer allocation failed");
        free(pcm_s32);
        free(src_buf);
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
    usb_wired_route_clear();
    audio_route_source_select(AUDIO_ROUTE_SOURCE_SD);
    audio_route_sd_set_playing(true);
    a2dp_source_push_pcm_reset();
    if (audio_route_sink() == AUDIO_ROUTE_SINK_BT) {
        usbpods_source_stream_start();
    }

    stats_reset_play((uint8_t)info.format);
    ESP_LOGI(TAG, "play %s (%s %lu Hz %u-bit)", path,
             media_format_name(info.format),
             (unsigned long)info.sample_rate, (unsigned)info.bits_per_sample);
    ULOG_LITE("MEDIA play %s (%s)\n", path, media_format_name(info.format));

    wired_writer_ctx_t ws;
    memset(&ws, 0, sizeof(ws));
    bool stream_eof = false;
    bool i2s_started = false;
    uint32_t i2s_rate = 0U;
    uint32_t i2s_bits = 0U;
    bool rate_rejected = false;
    pcm_resampler_t wired_rs;
    pcm_resampler_reset(&wired_rs);
    media_pace_t pace;
    memset(&pace, 0, sizeof(pace));
    media_pace_set_lead(&pace, 25000); /* BT slot 预填约 25 ms */

    while (!atomic_load(&s_stop_req)) {
        const uint32_t gen_start = audio_route_generation();
        size_t frames = 0U;
        media_stream_info_t chunk_info = info;
        const int rc = media_decoder_read_s32(dec, pcm_s32, MEDIA_CHUNK_FRAMES,
                                              &frames, &chunk_info);
        if (rc == 0) {
            stream_eof = true;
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

        if (audio_route_generation() != gen_start || audio_route_source() != AUDIO_ROUTE_SOURCE_SD) {
            if (ws.active) {
                wired_writer_stop(&ws, false);
            }
            if (i2s_started) {
                i2s_out_stop();
                i2s_started = false;
            }
            pcm_resampler_reset(&wired_rs);
            continue;
        }

        if (info.sample_rate > 192000U) {
            ESP_LOGE(TAG, "source rate %lu > 192000 unsupported",
                     (unsigned long)info.sample_rate);
            stats_note_error(false);
            rate_rejected = true;
            break;
        }
        const uint8_t src_bits = (info.bits_per_sample > 16U) ? 24U : 16U;
        const audio_route_sink_t sink = audio_route_sink();

        if (sink == AUDIO_ROUTE_SINK_BT) {
            media_pace_set_lead(&pace, 25000);
            if (ws.active) {
                wired_writer_stop(&ws, false);
            }
            if (i2s_started) {
                i2s_out_stop();
                i2s_started = false;
                i2s_rate = 0U;
                i2s_bits = 0U;
            }
            if (src_bits == 24U) {
                media_pcm_s32_to_s24_le(pcm_s32, out_buf, frames);
            } else {
                media_pcm_s32_to_s16(pcm_s32, (int16_t *)(void *)out_buf, frames);
            }
            /* 以约 1 ms 的源帧切片推给 BT，并按切片节拍等待。
               整块 240 帧（5.4 ms @44.1k）一次推送会让 480 样本 slot 的
               提交间隔在 5–11 ms 间抖动，AAC-ELD 编码批处理因此出现
               2AU 包/30–44 ms 发送间隔，耳机端表现为断音/锯齿停顿。
               1 ms 切片与 USB PCM 的到达节奏一致，slot 提交与编码包发送平稳。 */
            const size_t frame_bytes = (src_bits == 24U) ? 6U : 4U;
            size_t slice_goal = (size_t)(info.sample_rate / 1000U);
            if (slice_goal == 0U) {
                slice_goal = 1U;
            }
            bool bt_ok = true;
            size_t off = 0U;
            while (off < frames) {
                size_t n = frames - off;
                if (n > slice_goal) {
                    n = slice_goal;
                }
                if (!audio_route_bt_push_pcm(out_buf + off * frame_bytes, n,
                                             info.sample_rate, src_bits)) {
                    bt_ok = false;
                }
                media_pace(&pace, n, info.sample_rate);
                off += n;
            }
            stats_note_chunk(&info, frames, 0U, 0U, false, bt_ok);
            continue;
        }

        /* 有线输出：解析目标格式（高于源时无效，静音不升采样）。 */
        media_pace_set_lead(&pace, 0);
        uint32_t target_rate = 0U;
        uint8_t target_bits = 0U;
        if (!audio_route_resolve_wired_format(info.sample_rate, info.bits_per_sample,
                                              &target_rate, &target_bits)) {
            if (i2s_started) {
                i2s_out_stop();
                i2s_started = false;
            }
            media_pace(&pace, frames, info.sample_rate);
            stats_note_chunk(&info, frames, 0U, 0U, false, false);
            continue;
        }

        if (!i2s_started || target_rate != i2s_rate || target_bits != i2s_bits) {
            if (i2s_started) {
                if (ws.active) {
                    wired_writer_stop(&ws, false);
                }
                i2s_out_stop();
                i2s_started = false;
            }
            if (i2s_out_start(target_rate, target_bits)) {
                i2s_started = true;
                i2s_rate = target_rate;
                i2s_bits = target_bits;
                pcm_resampler_reset(&wired_rs);
                if (wired_writer_start(&ws, target_bits)) {
                    /* 异步写出任务已接管 I2S1 写入。 */
                }
            } else {
                i2s_started = false;
                ESP_LOGW(TAG, "i2s start failed at %lu Hz/%u-bit",
                         (unsigned long)target_rate, (unsigned)target_bits);
            }
        }

        if (src_bits == 24U) {
            media_pcm_s32_to_s24_le(pcm_s32, src_buf, frames);
        } else {
            media_pcm_s32_to_s16(pcm_s32, (int16_t *)(void *)src_buf, frames);
        }
        const size_t out_frame_bytes = (target_bits == 24U) ? 6U : 4U;
        const size_t out_cap_frames = ((size_t)MEDIA_OUT_CAP_FRAMES * 6U) / out_frame_bytes;
        const size_t out_frames = pcm_resampler_process(
            &wired_rs, src_buf, frames, src_bits,
            info.sample_rate, target_rate,
            out_buf, target_bits, out_cap_frames);

        if (audio_route_generation() != gen_start ||
            audio_route_source() != AUDIO_ROUTE_SOURCE_SD ||
            audio_route_sink() != AUDIO_ROUTE_SINK_WIRED) {
            if (ws.active) {
                wired_writer_stop(&ws, false);
            }
            if (i2s_started) {
                i2s_out_stop();
                i2s_started = false;
            }
            pcm_resampler_reset(&wired_rs);
            continue;
        }
        if (i2s_started && out_frames > 0U) {
            bool ok = true;
            if (ws.active) {
                ok = wired_writer_push(&ws, out_buf, out_frames, gen_start);
            } else {
                if (target_bits == 24U) {
                    ok = i2s_out_write_s24(out_buf, out_frames, MEDIA_I2S_TIMEOUT_MS);
                } else {
                    ok = i2s_out_write_s16((const int16_t *)(const void *)out_buf, out_frames,
                                           MEDIA_I2S_TIMEOUT_MS);
                }
            }
            if (!ok) {
                if (ws.active) {
                    if (atomic_load(&ws.failed)) {
                        stats_note_error(true);
                    }
                    wired_writer_stop(&ws, false);
                }
                i2s_out_stop();
                i2s_started = false;
            }
        } else if (!i2s_started) {
            media_pace(&pace, frames, info.sample_rate);
        }
        stats_note_chunk(&info, frames,
                         i2s_started ? i2s_rate : 0U,
                         i2s_started ? i2s_bits : 0U,
                         i2s_started, false);
    }

    if (rate_rejected) {
        ULOG_LITE("MEDIA source rate rejected: %lu\n", (unsigned long)info.sample_rate);
    }
    if (ws.active) {
        const bool drain = stream_eof && !atomic_load(&s_stop_req);
        wired_writer_stop(&ws, drain);
        if (atomic_load(&ws.failed)) {
            stats_note_error(true);
        }
    }
    if (i2s_started) {
        i2s_out_stop();
    }
    audio_route_sd_set_playing(false);
    if (audio_route_sink() == AUDIO_ROUTE_SINK_BT) {
        a2dp_source_push_pcm_reset();
    }
    media_decoder_close(dec);
    free(pcm_s32);
    free(src_buf);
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
