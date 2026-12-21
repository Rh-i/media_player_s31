/**
 * @file media_decoder.c
 * @brief SD 本地音频解码统一接口实现（dr_libs + FDK-AAC ADTS/RAW M4A）。
 */

#include "device/audio/media_decoder.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "device/audio/aac_decoder.h"
#include "device/audio/media_io.h"
#include "device/audio/media_m4a.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

#include "dr_flac.h"
#include "dr_mp3.h"
#include "dr_wav.h"

static const char *TAG = "media_decoder";

#define AAC_IN_BUF_SIZE   8192U
#define AAC_MAX_FRAMES    2048U
#define M4A_AU_MAX        16384U
#define SD_READ_CHUNK_MAX 2048U

struct media_decoder {
    media_fmt_t fmt;
    media_io_t  io;
    uint32_t    sample_rate;
    uint8_t     channels;
    uint8_t     bits_per_sample;
    uint64_t    total_frames;
    union {
        struct {
            aac_decoder_t *dec;
            uint8_t      *in_buf;
            size_t        in_len;
            bool          eof;
            int16_t      *pcm;
            size_t        pcm_frames;
            size_t        pcm_pos;
            uint32_t      errors;
        } aac;
        struct {
            media_m4a_t  *demux;
            aac_decoder_t *dec;
            uint8_t      *au_buf;
            int16_t      *pcm;
            size_t        pcm_frames;
            size_t        pcm_pos;
            bool          eof;
            uint32_t      errors;
        } m4a;
        drwav  wav;
        drflac *flac;
        drmp3  *mp3;
    } u;
};

static void *dec_calloc(size_t n, size_t size)
{
    void *p = heap_caps_calloc(n, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = calloc(n, size);
    }
    return p;
}

static size_t io_read_cb(void *user, void *out, size_t bytes)
{
    return media_io_read((media_io_t *)user, out, bytes);
}

static int io_whence(int origin)
{
    /* DRWAV/DRFLAC/DRMP3 seek origin enums share SET=0, CUR=1, END=2. */
    return (origin == 1) ? SEEK_CUR : ((origin == 2) ? SEEK_END : SEEK_SET);
}

static size_t wav_read_cb(void *user, void *out, size_t bytes)
{
    return io_read_cb(user, out, bytes);
}
static drwav_bool32 wav_seek_cb(void *user, int offset, drwav_seek_origin origin)
{
    return media_io_seek((media_io_t *)user, offset, io_whence((int)origin))
               ? DRWAV_TRUE : DRWAV_FALSE;
}
static drwav_bool32 wav_tell_cb(void *user, drwav_int64 *cursor)
{
    const int64_t pos = media_io_tell((media_io_t *)user);
    if (pos < 0) return DRWAV_FALSE;
    *cursor = (drwav_int64)pos;
    return DRWAV_TRUE;
}

static size_t flac_read_cb(void *user, void *out, size_t bytes)
{
    return io_read_cb(user, out, bytes);
}
static drflac_bool32 flac_seek_cb(void *user, int offset, drflac_seek_origin origin)
{
    return media_io_seek((media_io_t *)user, offset, io_whence((int)origin))
               ? DRFLAC_TRUE : DRFLAC_FALSE;
}
static drflac_bool32 flac_tell_cb(void *user, drflac_int64 *cursor)
{
    const int64_t pos = media_io_tell((media_io_t *)user);
    if (pos < 0) return DRFLAC_FALSE;
    *cursor = (drflac_int64)pos;
    return DRFLAC_TRUE;
}

static size_t mp3_read_cb(void *user, void *out, size_t bytes)
{
    return io_read_cb(user, out, bytes);
}
static drmp3_bool32 mp3_seek_cb(void *user, int offset, drmp3_seek_origin origin)
{
    return media_io_seek((media_io_t *)user, offset, io_whence((int)origin))
               ? DRMP3_TRUE : DRMP3_FALSE;
}
static drmp3_bool32 mp3_tell_cb(void *user, drmp3_int64 *cursor)
{
    const int64_t pos = media_io_tell((media_io_t *)user);
    if (pos < 0) return DRMP3_FALSE;
    *cursor = (drmp3_int64)pos;
    return DRMP3_TRUE;
}

const char *media_format_name(media_fmt_t fmt)
{
    switch (fmt) {
        case MEDIA_FMT_AAC_ADTS: return "aac";
        case MEDIA_FMT_M4A:      return "m4a";
        case MEDIA_FMT_WAV:      return "wav";
        case MEDIA_FMT_FLAC:     return "flac";
        case MEDIA_FMT_MP3:      return "mp3";
        default:                 return "unknown";
    }
}

static media_fmt_t format_from_path(const char *path)
{
    if (path == NULL) {
        return MEDIA_FMT_UNKNOWN;
    }
    const char *dot = strrchr(path, '.');
    if (dot == NULL) {
        return MEDIA_FMT_UNKNOWN;
    }
    char ext[8] = {0};
    size_t n = strlen(dot + 1);
    if (n >= sizeof(ext)) {
        return MEDIA_FMT_UNKNOWN;
    }
    for (size_t i = 0U; i < n; ++i) {
        ext[i] = (char)tolower((unsigned char)dot[1 + i]);
    }
    if (strcmp(ext, "aac") == 0 || strcmp(ext, "adts") == 0) {
        return MEDIA_FMT_AAC_ADTS;
    }
    if (strcmp(ext, "wav") == 0 || strcmp(ext, "wave") == 0) {
        return MEDIA_FMT_WAV;
    }
    if (strcmp(ext, "flac") == 0) {
        return MEDIA_FMT_FLAC;
    }
    if (strcmp(ext, "mp3") == 0) {
        return MEDIA_FMT_MP3;
    }
    if (strcmp(ext, "m4a") == 0) {
        return MEDIA_FMT_M4A;
    }
    return MEDIA_FMT_UNKNOWN;
}

media_decoder_t *media_decoder_open(const char *path, media_fmt_t fmt)
{
    if (path == NULL || path[0] == '\0') {
        return NULL;
    }
    if (fmt == MEDIA_FMT_UNKNOWN) {
        fmt = format_from_path(path);
    }
    if (fmt == MEDIA_FMT_UNKNOWN) {
        ESP_LOGE(TAG, "unknown format: %s", path);
        return NULL;
    }

    media_decoder_t *dec = (media_decoder_t *)calloc(1U, sizeof(*dec));
    if (dec == NULL) {
        return NULL;
    }
    dec->fmt = fmt;

    switch (fmt) {
        case MEDIA_FMT_AAC_ADTS: {
            if (!media_io_open(&dec->io, path)) {
                ESP_LOGE(TAG, "open failed: %s", path);
                break;
            }
            dec->u.aac.dec = aac_decoder_open();
            dec->u.aac.in_buf = (uint8_t *)dec_calloc(1U, AAC_IN_BUF_SIZE);
            dec->u.aac.pcm = (int16_t *)dec_calloc(AAC_MAX_FRAMES * 2U, sizeof(int16_t));
            if (dec->u.aac.dec == NULL || dec->u.aac.in_buf == NULL || dec->u.aac.pcm == NULL) {
                ESP_LOGE(TAG, "AAC decoder allocation failed");
                aac_decoder_close(dec->u.aac.dec);
                free(dec->u.aac.in_buf);
                free(dec->u.aac.pcm);
                media_io_close(&dec->io);
                break;
            }
            dec->channels = 2U;
            dec->bits_per_sample = 16U;
            dec->sample_rate = 0U;
            return dec;
        }
        case MEDIA_FMT_M4A: {
            dec->u.m4a.demux = media_m4a_open(path);
            if (dec->u.m4a.demux == NULL) {
                ESP_LOGE(TAG, "M4A demux open failed: %s", path);
                break;
            }
            media_m4a_info_t mi;
            memset(&mi, 0, sizeof(mi));
            if (!media_m4a_get_info(dec->u.m4a.demux, &mi) || mi.asc_len == 0U) {
                ESP_LOGE(TAG, "M4A get info failed");
                media_m4a_close(dec->u.m4a.demux);
                dec->u.m4a.demux = NULL;
                break;
            }
            dec->u.m4a.dec = aac_decoder_open_raw(mi.asc, mi.asc_len);
            dec->u.m4a.au_buf = (uint8_t *)dec_calloc(1U, M4A_AU_MAX);
            dec->u.m4a.pcm = (int16_t *)dec_calloc(AAC_MAX_FRAMES * 2U, sizeof(int16_t));
            if (dec->u.m4a.dec == NULL || dec->u.m4a.au_buf == NULL ||
                dec->u.m4a.pcm == NULL) {
                ESP_LOGE(TAG, "M4A decoder allocation failed");
                aac_decoder_close(dec->u.m4a.dec);
                free(dec->u.m4a.au_buf);
                free(dec->u.m4a.pcm);
                media_m4a_close(dec->u.m4a.demux);
                dec->u.m4a.demux = NULL;
                break;
            }
            dec->channels = 2U;
            dec->bits_per_sample = 16U;
            dec->sample_rate = mi.sample_rate;
            dec->total_frames = 0U;
            return dec;
        }
        case MEDIA_FMT_WAV: {
            if (!media_io_open(&dec->io, path)) {
                ESP_LOGE(TAG, "WAV open failed: %s", path);
                break;
            }
            if (!drwav_init(&dec->u.wav, wav_read_cb, wav_seek_cb, wav_tell_cb,
                            &dec->io, NULL)) {
                ESP_LOGE(TAG, "WAV init failed: %s", path);
                media_io_close(&dec->io);
                break;
            }
            if (dec->u.wav.channels != 1U && dec->u.wav.channels != 2U) {
                ESP_LOGE(TAG, "WAV unsupported channels: %u", (unsigned)dec->u.wav.channels);
                drwav_uninit(&dec->u.wav);
                media_io_close(&dec->io);
                break;
            }
            dec->sample_rate = dec->u.wav.sampleRate;
            dec->channels = dec->u.wav.channels;
            dec->bits_per_sample = (uint8_t)dec->u.wav.bitsPerSample;
            dec->total_frames = dec->u.wav.totalPCMFrameCount;
            return dec;
        }
        case MEDIA_FMT_FLAC: {
            if (!media_io_open(&dec->io, path)) {
                ESP_LOGE(TAG, "FLAC open failed: %s", path);
                break;
            }
            dec->u.flac = drflac_open(flac_read_cb, flac_seek_cb, flac_tell_cb,
                                      &dec->io, NULL);
            if (dec->u.flac == NULL) {
                ESP_LOGE(TAG, "FLAC init failed: %s", path);
                media_io_close(&dec->io);
                break;
            }
            if (dec->u.flac->channels != 1U && dec->u.flac->channels != 2U) {
                ESP_LOGE(TAG, "FLAC unsupported channels: %u", (unsigned)dec->u.flac->channels);
                drflac_close(dec->u.flac);
                media_io_close(&dec->io);
                break;
            }
            dec->sample_rate = dec->u.flac->sampleRate;
            dec->channels = dec->u.flac->channels;
            dec->bits_per_sample = dec->u.flac->bitsPerSample;
            dec->total_frames = dec->u.flac->totalPCMFrameCount;
            return dec;
        }
        case MEDIA_FMT_MP3: {
            if (!media_io_open(&dec->io, path)) {
                ESP_LOGE(TAG, "MP3 open failed: %s", path);
                break;
            }
            dec->u.mp3 = (drmp3 *)dec_calloc(1U, sizeof(drmp3));
            if (dec->u.mp3 == NULL) {
                media_io_close(&dec->io);
                break;
            }
            if (!drmp3_init(dec->u.mp3, mp3_read_cb, mp3_seek_cb, mp3_tell_cb,
                            NULL, &dec->io, NULL)) {
                ESP_LOGE(TAG, "MP3 init failed: %s", path);
                free(dec->u.mp3);
                media_io_close(&dec->io);
                break;
            }
            if (dec->u.mp3->channels != 1U && dec->u.mp3->channels != 2U) {
                ESP_LOGE(TAG, "MP3 unsupported channels: %u", (unsigned)dec->u.mp3->channels);
                drmp3_uninit(dec->u.mp3);
                free(dec->u.mp3);
                media_io_close(&dec->io);
                break;
            }
            dec->sample_rate = dec->u.mp3->sampleRate;
            dec->channels = dec->u.mp3->channels;
            dec->bits_per_sample = 16U;
            dec->total_frames = 0U;
            return dec;
        }
        default:
            break;
    }

    free(dec);
    return NULL;
}

void media_decoder_close(media_decoder_t *dec)
{
    if (dec == NULL) {
        return;
    }
    switch (dec->fmt) {
        case MEDIA_FMT_AAC_ADTS:
            if (dec->u.aac.dec != NULL) {
                aac_decoder_close(dec->u.aac.dec);
            }
            media_io_close(&dec->io);
            free(dec->u.aac.in_buf);
            free(dec->u.aac.pcm);
            break;
        case MEDIA_FMT_M4A:
            if (dec->u.m4a.dec != NULL) {
                aac_decoder_close(dec->u.m4a.dec);
            }
            if (dec->u.m4a.demux != NULL) {
                media_m4a_close(dec->u.m4a.demux);
            }
            free(dec->u.m4a.au_buf);
            free(dec->u.m4a.pcm);
            break;
        case MEDIA_FMT_WAV:
            drwav_uninit(&dec->u.wav);
            media_io_close(&dec->io);
            break;
        case MEDIA_FMT_FLAC:
            if (dec->u.flac != NULL) {
                drflac_close(dec->u.flac);
            }
            media_io_close(&dec->io);
            break;
        case MEDIA_FMT_MP3:
            if (dec->u.mp3 != NULL) {
                drmp3_uninit(dec->u.mp3);
                free(dec->u.mp3);
            }
            media_io_close(&dec->io);
            break;
        default:
            break;
    }
    free(dec);
}

bool media_decoder_get_info(const media_decoder_t *dec, media_stream_info_t *info)
{
    if (dec == NULL || info == NULL) {
        return false;
    }
    info->format = dec->fmt;
    info->sample_rate = dec->sample_rate;
    info->channels = 2U;
    info->bits_per_sample = dec->bits_per_sample;
    info->total_frames = dec->total_frames;
    return true;
}

static void expand_mono_s32(int32_t *buf, size_t frames)
{
    for (size_t i = frames; i > 0U; --i) {
        const int32_t v = buf[i - 1U];
        buf[(i - 1U) * 2U] = v;
        buf[(i - 1U) * 2U + 1U] = v;
    }
}

static int32_t float_to_s32_left(float f)
{
    if (!(f > -1.0f)) {
        f = -1.0f;
    }
    if (f > 1.0f) {
        f = 1.0f;
    }
    int32_t v24 = (int32_t)(f * 8388607.0f);
    if (v24 > 8388607) v24 = 8388607;
    if (v24 < -8388608) v24 = -8388608;
    return v24 << 8;
}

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
    return len - 1U;
}

static int read_aac_s32(media_decoder_t *dec, int32_t *out, size_t max_frames,
                        size_t *frames_out)
{
    if (max_frames > AAC_MAX_FRAMES) {
        max_frames = AAC_MAX_FRAMES;
    }
    /* 先输出上一帧剩余的 PCM（帧长可能大于调用方 chunk 大小）。 */
    if (dec->u.aac.pcm_pos < dec->u.aac.pcm_frames) {
        const size_t avail = dec->u.aac.pcm_frames - dec->u.aac.pcm_pos;
        const size_t n = (avail < max_frames) ? avail : max_frames;
        const int16_t *src = dec->u.aac.pcm + dec->u.aac.pcm_pos * 2U;
        for (size_t i = 0U; i < n * 2U; ++i) {
            out[i] = (int32_t)src[i] << 16;
        }
        dec->u.aac.pcm_pos += n;
        *frames_out = n;
        return 1;
    }
    for (uint32_t guard = 0U; guard < 64U; ++guard) {
        if (dec->u.aac.in_len == 0U && !dec->u.aac.eof) {
            const size_t got = media_io_read(&dec->io, dec->u.aac.in_buf,
                                             AAC_IN_BUF_SIZE);
            if (got > 0U) {
                dec->u.aac.in_len = got;
            } else {
                dec->u.aac.eof = true;
            }
        }
        if (dec->u.aac.in_len == 0U && dec->u.aac.eof) {
            return 0;
        }
        size_t consumed = 0U;
        size_t frames = 0U;
        aac_decoder_info_t info;
        memset(&info, 0, sizeof(info));
        const int rc = aac_decoder_decode(dec->u.aac.dec, dec->u.aac.in_buf,
                                          dec->u.aac.in_len, &consumed,
                                          dec->u.aac.pcm, AAC_MAX_FRAMES,
                                          &frames, &info);
        if (consumed > dec->u.aac.in_len) {
            consumed = dec->u.aac.in_len;
        }
        if (consumed > 0U) {
            if (consumed < dec->u.aac.in_len) {
                memmove(dec->u.aac.in_buf, dec->u.aac.in_buf + consumed,
                        dec->u.aac.in_len - consumed);
            }
            dec->u.aac.in_len -= consumed;
        }
        if (rc == AAC_DECODER_FRAME && frames > 0U) {
            if (info.sample_rate > 0U) {
                dec->sample_rate = info.sample_rate;
            }
            if (frames > AAC_MAX_FRAMES) {
                frames = AAC_MAX_FRAMES;
            }
            dec->u.aac.pcm_frames = frames;
            dec->u.aac.pcm_pos = 0U;
            const size_t n = (frames < max_frames) ? frames : max_frames;
            for (size_t i = 0U; i < n * 2U; ++i) {
                out[i] = (int32_t)dec->u.aac.pcm[i] << 16;
            }
            dec->u.aac.pcm_pos = n;
            *frames_out = n;
            return 1;
        }
        if (rc == AAC_DECODER_NEED_MORE) {
            if (dec->u.aac.eof) {
                return 0;
            }
            if (dec->u.aac.in_len >= AAC_IN_BUF_SIZE) {
                const size_t skip = adts_skip_to_sync(dec->u.aac.in_buf, dec->u.aac.in_len);
                memmove(dec->u.aac.in_buf, dec->u.aac.in_buf + skip,
                        dec->u.aac.in_len - skip);
                dec->u.aac.in_len -= skip;
                ++dec->u.aac.errors;
            }
            continue;
        }
        ++dec->u.aac.errors;
        if (dec->u.aac.in_len > 0U) {
            size_t skip = adts_skip_to_sync(dec->u.aac.in_buf, dec->u.aac.in_len);
            if (skip == 0U) skip = 1U;
            memmove(dec->u.aac.in_buf, dec->u.aac.in_buf + skip,
                    dec->u.aac.in_len - skip);
            dec->u.aac.in_len -= skip;
        }
    }
    return -1;
}

static int read_m4a_s32(media_decoder_t *dec, int32_t *out, size_t max_frames,
                        size_t *frames_out)
{
    if (max_frames > AAC_MAX_FRAMES) {
        max_frames = AAC_MAX_FRAMES;
    }
    if (dec->u.m4a.pcm_pos < dec->u.m4a.pcm_frames) {
        const size_t avail = dec->u.m4a.pcm_frames - dec->u.m4a.pcm_pos;
        const size_t n = (avail < max_frames) ? avail : max_frames;
        const int16_t *src = dec->u.m4a.pcm + dec->u.m4a.pcm_pos * 2U;
        for (size_t i = 0U; i < n * 2U; ++i) {
            out[i] = (int32_t)src[i] << 16;
        }
        dec->u.m4a.pcm_pos += n;
        *frames_out = n;
        return 1;
    }
    if (dec->u.m4a.eof) {
        return 0;
    }
    for (uint32_t guard = 0U; guard < 8U; ++guard) {
        size_t au_len = 0U;
        const int rc = media_m4a_read_frame(dec->u.m4a.demux, dec->u.m4a.au_buf,
                                            M4A_AU_MAX, &au_len);
        if (rc == 0) {
            dec->u.m4a.eof = true;
            return 0;
        }
        if (rc < 0) {
            ++dec->u.m4a.errors;
            return -1;
        }
        size_t consumed = 0U;
        size_t frames = 0U;
        aac_decoder_info_t info;
        memset(&info, 0, sizeof(info));
        const int drc = aac_decoder_decode(dec->u.m4a.dec, dec->u.m4a.au_buf, au_len,
                                           &consumed, dec->u.m4a.pcm, AAC_MAX_FRAMES,
                                           &frames, &info);
        if (drc == AAC_DECODER_FRAME && frames > 0U) {
            if (info.sample_rate > 0U) {
                dec->sample_rate = info.sample_rate;
            }
            if (frames > AAC_MAX_FRAMES) {
                frames = AAC_MAX_FRAMES;
            }
            dec->u.m4a.pcm_frames = frames;
            dec->u.m4a.pcm_pos = 0U;
            const size_t n = (frames < max_frames) ? frames : max_frames;
            for (size_t i = 0U; i < n * 2U; ++i) {
                out[i] = (int32_t)dec->u.m4a.pcm[i] << 16;
            }
            dec->u.m4a.pcm_pos = n;
            *frames_out = n;
            return 1;
        }
        ++dec->u.m4a.errors;
        if (drc == AAC_DECODER_NEED_MORE) {
            continue;
        }
        continue;
    }
    return -1;
}

int media_decoder_read_s32(media_decoder_t *dec, int32_t *out, size_t max_frames,
                           size_t *frames_out, media_stream_info_t *info_out)
{
    if (frames_out != NULL) {
        *frames_out = 0U;
    }
    if (dec == NULL || out == NULL || max_frames == 0U) {
        return -1;
    }
    if (info_out != NULL) {
        media_decoder_get_info(dec, info_out);
    }

    size_t frames = 0U;
    switch (dec->fmt) {
        case MEDIA_FMT_WAV: {
            const size_t n = (max_frames > SD_READ_CHUNK_MAX) ? SD_READ_CHUNK_MAX : max_frames;
            frames = (size_t)drwav_read_pcm_frames_s32(&dec->u.wav, n, (drwav_int32 *)(void *)out);
            if (frames == 0U) {
                return 0;
            }
            if (dec->channels == 1U) {
                expand_mono_s32(out, frames);
            }
            break;
        }
        case MEDIA_FMT_FLAC: {
            const size_t n = (max_frames > SD_READ_CHUNK_MAX) ? SD_READ_CHUNK_MAX : max_frames;
            frames = (size_t)drflac_read_pcm_frames_s32(dec->u.flac, n, (drflac_int32 *)(void *)out);
            if (frames == 0U) {
                return 0;
            }
            if (dec->channels == 1U) {
                expand_mono_s32(out, frames);
            }
            break;
        }
        case MEDIA_FMT_MP3: {
            const size_t n = (max_frames > SD_READ_CHUNK_MAX) ? SD_READ_CHUNK_MAX : max_frames;
            float *fbuf = (float *)(void *)out;
            frames = (size_t)drmp3_read_pcm_frames_f32(dec->u.mp3, n, fbuf);
            if (frames == 0U) {
                return 0;
            }
            if (dec->u.mp3->sampleRate > 0U) {
                dec->sample_rate = dec->u.mp3->sampleRate;
            }
            if (dec->channels == 1U) {
                for (size_t i = frames; i > 0U; --i) {
                    const int32_t v = float_to_s32_left(fbuf[i - 1U]);
                    out[(i - 1U) * 2U] = v;
                    out[(i - 1U) * 2U + 1U] = v;
                }
            } else {
                for (size_t i = 0U; i < frames * 2U; ++i) {
                    out[i] = float_to_s32_left(fbuf[i]);
                }
            }
            break;
        }
        case MEDIA_FMT_AAC_ADTS: {
            const int rc = read_aac_s32(dec, out, max_frames, &frames);
            if (rc <= 0) {
                return rc;
            }
            break;
        }
        case MEDIA_FMT_M4A: {
            const int rc = read_m4a_s32(dec, out, max_frames, &frames);
            if (rc <= 0) {
                return rc;
            }
            break;
        }
        default:
            return -1;
    }

    if (frames_out != NULL) {
        *frames_out = frames;
    }
    if (info_out != NULL) {
        media_decoder_get_info(dec, info_out);
    }
    return 1;
}

void media_pcm_s32_to_s24_le(const int32_t *in, uint8_t *out, size_t frames)
{
    for (size_t i = 0U; i < frames * 2U; ++i) {
        const uint32_t u = ((uint32_t)in[i]) >> 8;
        out[i * 3U + 0U] = (uint8_t)(u & 0xFFU);
        out[i * 3U + 1U] = (uint8_t)((u >> 8) & 0xFFU);
        out[i * 3U + 2U] = (uint8_t)((u >> 16) & 0xFFU);
    }
}

void media_pcm_s32_to_s16(const int32_t *in, int16_t *out, size_t frames)
{
    for (size_t i = 0U; i < frames * 2U; ++i) {
        int32_t v = in[i] >> 16;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        out[i] = (int16_t)v;
    }
}
