/**
 * @file media_m4a.c
 * @brief 最小 MP4/M4A AAC 解复用器实现。
 */

#include "device/audio/media_m4a.h"
#include "device/audio/media_io.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "media_m4a";

#define M4A_MOOV_MAX_SIZE (16U * 1024U * 1024U)
#define M4A_MAX_SAMPLES   2000000U
#define M4A_MAX_CHUNKS    2000000U
#define M4A_MAX_ASC       64U

typedef struct {
    const uint8_t *data;
    size_t len;
} box_view_t;

typedef struct {
    uint32_t first_chunk;
    uint32_t samples_per_chunk;
    uint32_t sample_desc_index;
} stsc_entry_t;

struct media_m4a {
    media_io_t io;
    uint32_t  sample_rate;
    uint8_t   channels;
    uint8_t   asc[M4A_MAX_ASC];
    size_t    asc_len;

    uint32_t  sample_count;
    uint32_t  default_size;
    uint32_t *sizes;          /* NULL when default_size != 0 */

    stsc_entry_t *stsc;
    uint32_t  stsc_count;

    uint64_t *chunk_offsets;
    uint32_t  chunk_count;

    /* iteration state */
    uint32_t  cur_chunk;          /* 0-based chunk index */
    uint32_t  cur_sample_index;
    uint32_t  samples_in_chunk;
    uint32_t  cur_sample_in_chunk;
    uint32_t  stsc_idx;
    uint64_t  cur_offset;
    bool      chunk_open;
};

static void *m4a_alloc(size_t n)
{
    void *p = heap_caps_calloc(1U, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = calloc(1U, n);
    }
    return p;
}

static uint16_t be16(const uint8_t *p)
{
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint64_t be64(const uint8_t *p)
{
    return ((uint64_t)be32(p) << 32) | (uint64_t)be32(p + 4);
}

/* 从范围 [p, end) 读取一个 box；payload 不含 box header。 */
static bool next_box(const uint8_t **p, const uint8_t *end, box_view_t *out)
{
    if (p == NULL || *p == NULL || out == NULL || *p >= end) {
        return false;
    }
    const uint8_t *cur = *p;
    const size_t remain = (size_t)(end - cur);
    if (remain < 8U) {
        return false;
    }
    uint64_t size = be32(cur);
    const uint8_t *type = cur + 4;
    size_t header = 8U;
    if (size == 1U) {
        if (remain < 16U) {
            return false;
        }
        size = be64(cur + 8);
        header = 16U;
    } else if (size == 0U) {
        size = remain;
    }
    if (size < header || size > remain) {
        return false;
    }
    out->data = cur + header;
    out->len = (size_t)size - header;
    *p = cur + (size_t)size;
    (void)type;
    return true;
}

static bool box_type(const uint8_t *box_start, const char *type)
{
    return memcmp(box_start + 4, type, 4U) == 0;
}

/* 在容器 box 的 payload 中找指定类型子 box（返回第一个）。 */
static bool find_child_box(const uint8_t *payload, size_t len, const char *type,
                           box_view_t *out)
{
    const uint8_t *p = payload;
    const uint8_t *end = payload + len;
    while (p + 8U <= end) {
        const uint8_t *start = p;
        box_view_t b;
        if (!next_box(&p, end, &b)) {
            return false;
        }
        if (box_type(start, type)) {
            if (out != NULL) *out = b;
            return true;
        }
    }
    return false;
}

static bool parse_asc_sample_rate(const uint8_t *asc, size_t len, uint32_t *rate_out)
{
    if (asc == NULL || rate_out == NULL || len < 2U) {
        return false;
    }
    static const uint32_t rates[16] = {
        96000U, 88200U, 64000U, 48000U, 44100U, 32000U, 24000U, 22050U,
        16000U, 12000U, 11025U, 8000U, 7350U, 0U, 0U, 0U,
    };
    uint32_t bitpos = 0U;
    const uint32_t total_bits = (uint32_t)len * 8U;
    #define READ_BITS(n, dst) do { \
        if (bitpos + (n) > total_bits) return false; \
        uint32_t val_ = 0U; \
        for (uint32_t k_ = 0U; k_ < (n); ++k_) { \
            const uint32_t bi_ = bitpos + k_; \
            val_ = (val_ << 1) | ((asc[bi_ >> 3] >> (7U - (bi_ & 7U))) & 1U); \
        } \
        bitpos += (n); \
        (dst) = val_; \
    } while (0)

    uint32_t aot = 0U, sr_idx = 0U, chcfg = 0U;
    READ_BITS(5U, aot);
    if (aot == 31U) {
        uint32_t ext = 0U;
        READ_BITS(6U, ext);
        aot = 32U + ext;
    }
    READ_BITS(4U, sr_idx);
    uint32_t rate = 0U;
    if (sr_idx == 15U) {
        READ_BITS(24U, rate);
    } else {
        rate = rates[sr_idx & 15U];
    }
    READ_BITS(4U, chcfg);
    (void)chcfg;
    /* HE-AAC / PS 的扩展采样率（输出采样率）。 */
    if (aot == 5U || aot == 29U) {
        uint32_t ext_idx = 0U;
        READ_BITS(4U, ext_idx);
        if (ext_idx == 15U) {
            uint32_t ext_rate = 0U;
            READ_BITS(24U, ext_rate);
            if (ext_rate > 0U) rate = ext_rate;
        } else if (ext_idx < 13U && rates[ext_idx] > 0U) {
            rate = rates[ext_idx];
        }
    }
    #undef READ_BITS
    if (rate == 0U) {
        return false;
    }
    *rate_out = rate;
    return true;
}

static bool desc_read_len(const uint8_t *p, size_t end, size_t *pos, size_t *out_len)
{
    size_t len = 0U;
    for (int i = 0; i < 4; ++i) {
        if (*pos >= end) {
            return false;
        }
        const uint8_t b = p[(*pos)++];
        len = (len << 7) | (size_t)(b & 0x7FU);
        if ((b & 0x80U) == 0U) {
            *out_len = len;
            return true;
        }
    }
    return false;
}

static bool parse_descriptors(const uint8_t *p, size_t len, uint8_t *asc, size_t asc_cap,
                              size_t *asc_len, uint8_t *object_type)
{
    size_t pos = 0U;
    while (pos < len) {
        const uint8_t tag = p[pos++];
        size_t dlen = 0U;
        if (!desc_read_len(p, len, &pos, &dlen) || pos + dlen > len) {
            return false;
        }
        const uint8_t *body = p + pos;
        if (tag == 0x03U) {
            /* ES_Descriptor */
            if (dlen < 3U) return false;
            uint8_t flags = body[2];
            size_t skip = 3U;
            if ((flags & 0x80U) != 0U) skip += 2U;
            if ((flags & 0x40U) != 0U) {
                if (skip >= dlen) return false;
                skip += 1U + body[skip];
            }
            if ((flags & 0x20U) != 0U) skip += 2U;
            if (skip > dlen) return false;
            if (parse_descriptors(body + skip, dlen - skip, asc, asc_cap, asc_len, object_type)) {
                return true;
            }
        } else if (tag == 0x04U) {
            /* DecoderConfigDescriptor */
            if (dlen < 13U) return false;
            if (object_type != NULL) *object_type = body[0];
            if (dlen > 13U &&
                parse_descriptors(body + 13U, dlen - 13U, asc, asc_cap, asc_len, object_type)) {
                return true;
            }
        } else if (tag == 0x05U) {
            /* DecoderSpecificInfo = AudioSpecificConfig */
            if (dlen > asc_cap) return false;
            memcpy(asc, body, dlen);
            *asc_len = dlen;
            return true;
        }
        pos += dlen;
    }
    return false;
}

static bool parse_esds(const uint8_t *payload, size_t len, uint8_t *asc, size_t asc_cap,
                       size_t *asc_len, uint8_t *object_type)
{
    if (len < 4U) {
        return false;
    }
    return parse_descriptors(payload + 4U, len - 4U, asc, asc_cap, asc_len, object_type);
}

static bool parse_stsd(const uint8_t *payload, size_t len, media_m4a_t *m,
                       bool *found_audio, bool *unsupported_codec)
{
    if (len < 8U) {
        return false;
    }
    const uint32_t entry_count = be32(payload + 4U);
    const uint8_t *p = payload + 8U;
    const uint8_t *end = payload + len;
    for (uint32_t i = 0U; i < entry_count && p + 8U <= end; ++i) {
        const uint8_t *start = p;
        box_view_t entry;
        if (!next_box(&p, end, &entry)) {
            break;
        }
        if (box_type(start, "enca")) {
            if (unsupported_codec != NULL) *unsupported_codec = true;
            continue;
        }
        if (!box_type(start, "mp4a")) {
            continue;
        }
        if (entry.len < 28U) {
            continue;
        }
        const uint8_t *q = entry.data;
        const uint16_t sample_entry_ver = be16(q + 8U);
        const uint16_t channels = be16(q + 16U);
        uint32_t sample_rate = be32(q + 24U) >> 16;
        size_t hdr = 28U;
        if (sample_entry_ver == 1U) {
            hdr += 16U;
        } else if (sample_entry_ver == 2U) {
            /* QuickTime v2 扩展更复杂；常见 m4a 为 v0。 */
            if (unsupported_codec != NULL) *unsupported_codec = true;
            continue;
        }
        if (entry.len < hdr) {
            continue;
        }
        const uint8_t *children = entry.data + hdr;
        const size_t child_len = entry.len - hdr;
        box_view_t esds;
        if (!find_child_box(children, child_len, "esds", &esds)) {
            continue;
        }
        uint8_t asc[M4A_MAX_ASC] = {0};
        size_t asc_len = 0U;
        uint8_t object_type = 0U;
        if (!parse_esds(esds.data, esds.len, asc, sizeof(asc), &asc_len, &object_type) ||
            asc_len == 0U) {
            continue;
        }
        if (object_type != 0x40U && object_type != 0x66U && object_type != 0x67U &&
            object_type != 0x68U) {
            if (unsupported_codec != NULL) *unsupported_codec = true;
            continue;
        }
        if (sample_rate == 0U) {
            (void)parse_asc_sample_rate(asc, asc_len, &sample_rate);
        }
        m->sample_rate = sample_rate;
        m->channels = (channels == 1U) ? 1U : 2U;
        memcpy(m->asc, asc, asc_len);
        m->asc_len = asc_len;
        if (found_audio != NULL) *found_audio = true;
        return true;
    }
    return false;
}

static bool parse_stsz(const uint8_t *payload, size_t len, media_m4a_t *m)
{
    if (len < 12U) {
        return false;
    }
    m->default_size = be32(payload + 4U);
    const uint32_t count = be32(payload + 8U);
    if (count == 0U || count > M4A_MAX_SAMPLES) {
        return false;
    }
    m->sample_count = count;
    if (m->default_size == 0U) {
        const size_t need = (size_t)count * 4U;
        if (len < 12U + need) {
            return false;
        }
        m->sizes = (uint32_t *)m4a_alloc(need);
        if (m->sizes == NULL) {
            return false;
        }
        for (uint32_t i = 0U; i < count; ++i) {
            m->sizes[i] = be32(payload + 12U + (size_t)i * 4U);
        }
    }
    return true;
}

static bool parse_stsc(const uint8_t *payload, size_t len, media_m4a_t *m)
{
    if (len < 8U) {
        return false;
    }
    const uint32_t count = be32(payload + 4U);
    if (count == 0U || count > 1000000U || len < 8U + (size_t)count * 12U) {
        return false;
    }
    m->stsc = (stsc_entry_t *)m4a_alloc((size_t)count * sizeof(stsc_entry_t));
    if (m->stsc == NULL) {
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const uint8_t *q = payload + 8U + (size_t)i * 12U;
        m->stsc[i].first_chunk = be32(q);
        m->stsc[i].samples_per_chunk = be32(q + 4U);
        m->stsc[i].sample_desc_index = be32(q + 8U);
    }
    m->stsc_count = count;
    return true;
}

static bool parse_stco(const uint8_t *payload, size_t len, media_m4a_t *m, bool is64)
{
    if (len < 8U) {
        return false;
    }
    const uint32_t count = be32(payload + 4U);
    const size_t esz = is64 ? 8U : 4U;
    if (count == 0U || count > M4A_MAX_CHUNKS || len < 8U + (size_t)count * esz) {
        return false;
    }
    m->chunk_offsets = (uint64_t *)m4a_alloc((size_t)count * sizeof(uint64_t));
    if (m->chunk_offsets == NULL) {
        return false;
    }
    for (uint32_t i = 0U; i < count; ++i) {
        const uint8_t *q = payload + 8U + (size_t)i * esz;
        m->chunk_offsets[i] = is64 ? be64(q) : (uint64_t)be32(q);
    }
    m->chunk_count = count;
    return true;
}

static bool parse_stbl(const uint8_t *payload, size_t len, media_m4a_t *m,
                       bool *has_stsd, bool *unsupported_codec)
{
    const uint8_t *p = payload;
    const uint8_t *end = payload + len;
    bool have_stsz = false;
    bool have_stsc = false;
    bool have_stco = false;
    while (p + 8U <= end) {
        const uint8_t *start = p;
        box_view_t b;
        if (!next_box(&p, end, &b)) {
            break;
        }
        if (box_type(start, "stsd")) {
            if (parse_stsd(b.data, b.len, m, has_stsd, unsupported_codec)) {
                /* parsed mp4a */
            }
        } else if (box_type(start, "stsz")) {
            have_stsz = parse_stsz(b.data, b.len, m);
        } else if (box_type(start, "stsc")) {
            have_stsc = parse_stsc(b.data, b.len, m);
        } else if (box_type(start, "stco")) {
            have_stco = parse_stco(b.data, b.len, m, false);
        } else if (box_type(start, "co64")) {
            have_stco = parse_stco(b.data, b.len, m, true);
        }
    }
    return have_stsz && have_stsc && have_stco;
}

static bool parse_minf(const uint8_t *payload, size_t len, media_m4a_t *m,
                       bool *has_stsd, bool *unsupported_codec)
{
    box_view_t stbl;
    if (!find_child_box(payload, len, "stbl", &stbl)) {
        return false;
    }
    return parse_stbl(stbl.data, stbl.len, m, has_stsd, unsupported_codec);
}

static bool parse_mdia(const uint8_t *payload, size_t len, media_m4a_t *m,
                       bool *is_audio, bool *has_stsd, bool *unsupported_codec)
{
    const uint8_t *p = payload;
    const uint8_t *end = payload + len;
    bool audio = false;
    box_view_t minf;
    bool have_minf = false;
    while (p + 8U <= end) {
        const uint8_t *start = p;
        box_view_t b;
        if (!next_box(&p, end, &b)) {
            break;
        }
        if (box_type(start, "hdlr")) {
            if (b.len >= 12U && memcmp(b.data + 8U, "soun", 4U) == 0) {
                audio = true;
            }
        } else if (box_type(start, "minf")) {
            minf = b;
            have_minf = true;
        }
    }
    if (is_audio != NULL) *is_audio = audio;
    if (!audio || !have_minf) {
        return false;
    }
    return parse_minf(minf.data, minf.len, m, has_stsd, unsupported_codec);
}

static bool parse_trak(const uint8_t *payload, size_t len, media_m4a_t *m,
                       bool *found_audio, bool *unsupported_codec)
{
    box_view_t mdia;
    if (!find_child_box(payload, len, "mdia", &mdia)) {
        return false;
    }
    bool is_audio = false;
    (void)parse_mdia(mdia.data, mdia.len, m, &is_audio, found_audio, unsupported_codec);
    return is_audio;
}

static bool parse_moov(const uint8_t *data, size_t len, media_m4a_t *m)
{
    const uint8_t *p = data;
    const uint8_t *end = data + len;
    bool found = false;
    bool unsupported = false;
    while (p + 8U <= end) {
        const uint8_t *start = p;
        box_view_t b;
        if (!next_box(&p, end, &b)) {
            break;
        }
        if (box_type(start, "mvex")) {
            ESP_LOGE(TAG, "fragmented MP4 (mvex) unsupported");
            return false;
        }
        if (box_type(start, "trak")) {
            (void)parse_trak(b.data, b.len, m, &found, &unsupported);
        }
    }
    if (!found) {
        ESP_LOGE(TAG, "no AAC mp4a track%s", unsupported ? " (unsupported codec)" : "");
        return false;
    }
    if (m->sample_count == 0U || m->chunk_count == 0U || m->stsc_count == 0U ||
        m->asc_len == 0U) {
        ESP_LOGE(TAG, "incomplete AAC sample tables");
        return false;
    }
    return true;
}

media_m4a_t *media_m4a_open(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        return NULL;
    }
    media_io_t io;
    if (!media_io_open(&io, path)) {
        ESP_LOGE(TAG, "open failed: %s", path);
        return NULL;
    }
    /* 扫描顶层 box 找 moov；记录并跳过 mdat 等大 box。 */
    if (!media_io_seek(&io, 0, SEEK_END)) {
        media_io_close(&io);
        return NULL;
    }
    const int64_t file_size = media_io_tell(&io);
    if (file_size < 16) {
        media_io_close(&io);
        return NULL;
    }
    uint64_t moov_pos = 0U;
    uint64_t moov_size = 0U;
    bool found_moov = false;
    bool seen_moof = false;
    uint64_t pos = 0U;
    while (pos + 8U <= (uint64_t)file_size) {
        uint8_t hdr[16];
        if (!media_io_seek(&io, (int64_t)pos, SEEK_SET) ||
            media_io_read(&io, hdr, 8U) != 8U) {
            break;
        }
        uint64_t size = be32(hdr);
        size_t header = 8U;
        if (size == 1U) {
            if (media_io_read(&io, hdr + 8U, 8U) != 8U) {
                break;
            }
            size = be64(hdr + 8U);
            header = 16U;
        } else if (size == 0U) {
            size = (uint64_t)file_size - pos;
        }
        if (size < header || pos + size > (uint64_t)file_size) {
            break;
        }
        if (memcmp(hdr + 4U, "moov", 4U) == 0) {
            moov_pos = pos + header;
            moov_size = size - header;
            found_moov = true;
        } else if (memcmp(hdr + 4U, "moof", 4U) == 0) {
            seen_moof = true;
        }
        pos += size;
    }
    if (!found_moov || moov_size == 0U || moov_size > M4A_MOOV_MAX_SIZE) {
        ESP_LOGE(TAG, "moov missing or too large");
        media_io_close(&io);
        return NULL;
    }
    if (seen_moof) {
        ESP_LOGE(TAG, "fragmented MP4 (moof) unsupported");
        media_io_close(&io);
        return NULL;
    }
    uint8_t *moov = (uint8_t *)m4a_alloc((size_t)moov_size);
    if (moov == NULL) {
        media_io_close(&io);
        return NULL;
    }
    if (!media_io_seek(&io, (int64_t)moov_pos, SEEK_SET) ||
        media_io_read(&io, moov, (size_t)moov_size) != (size_t)moov_size) {
        ESP_LOGE(TAG, "moov read failed");
        free(moov);
        media_io_close(&io);
        return NULL;
    }
    media_m4a_t *m = (media_m4a_t *)m4a_alloc(sizeof(media_m4a_t));
    if (m == NULL) {
        free(moov);
        media_io_close(&io);
        return NULL;
    }
    m->io = io;
    const bool ok = parse_moov(moov, (size_t)moov_size, m);
    free(moov);
    if (!ok) {
        media_m4a_close(m);
        return NULL;
    }
    m->cur_chunk = 0U;
    m->cur_sample_index = 0U;
    m->samples_in_chunk = 0U;
    m->cur_sample_in_chunk = 0U;
    m->stsc_idx = 0U;
    m->cur_offset = 0U;
    m->chunk_open = false;
    return m;
}

void media_m4a_close(media_m4a_t *m)
{
    if (m == NULL) {
        return;
    }
    media_io_close(&m->io);
    free(m->sizes);
    free(m->stsc);
    free(m->chunk_offsets);
    free(m);
}

bool media_m4a_get_info(const media_m4a_t *m, media_m4a_info_t *info)
{
    if (m == NULL || info == NULL) {
        return false;
    }
    memset(info, 0, sizeof(*info));
    info->sample_rate = m->sample_rate;
    info->channels = m->channels;
    info->sample_count = m->sample_count;
    info->asc_len = m->asc_len;
    if (m->asc_len <= sizeof(info->asc)) {
        memcpy(info->asc, m->asc, m->asc_len);
    }
    return true;
}

int media_m4a_read_frame(media_m4a_t *m, uint8_t *buf, size_t cap, size_t *len_out)
{
    if (m == NULL || buf == NULL || cap == 0U || len_out == NULL) {
        return -1;
    }
    *len_out = 0U;
    if (m->cur_sample_index >= m->sample_count) {
        return 0;
    }
    if (!m->chunk_open || m->cur_sample_in_chunk >= m->samples_in_chunk) {
        if (m->chunk_open) {
            ++m->cur_chunk;
            m->cur_sample_in_chunk = 0U;
            m->samples_in_chunk = 0U;
            m->chunk_open = false;
        }
        if (m->cur_chunk >= m->chunk_count) {
            return 0;
        }
        const uint32_t c1 = m->cur_chunk + 1U;
        while (m->stsc_idx + 1U < m->stsc_count &&
               m->stsc[m->stsc_idx + 1U].first_chunk <= c1) {
            ++m->stsc_idx;
        }
        if (m->stsc[m->stsc_idx].first_chunk > c1 ||
            m->stsc[m->stsc_idx].samples_per_chunk == 0U) {
            return -1;
        }
        m->samples_in_chunk = m->stsc[m->stsc_idx].samples_per_chunk;
        m->cur_offset = m->chunk_offsets[m->cur_chunk];
        m->chunk_open = true;
    }
    const uint32_t size = (m->default_size != 0U)
                              ? m->default_size
                              : m->sizes[m->cur_sample_index];
    if (size == 0U || size > cap || m->cur_offset > (uint64_t)0x7FFFFFFFU) {
        return -1;
    }
    /* AAC samples in a chunk are contiguous; only seek at chunk boundaries
       (or after a read error) so the 16 KiB stdio buffer can serve sequential
       frames without per-frame SD transactions. */
    if (media_io_tell(&m->io) != (int64_t)m->cur_offset) {
        if (!media_io_seek(&m->io, (int64_t)m->cur_offset, SEEK_SET)) {
            return -1;
        }
    }
    if (media_io_read(&m->io, buf, size) != size) {
        return -1;
    }
    *len_out = size;
    m->cur_offset += size;
    ++m->cur_sample_in_chunk;
    ++m->cur_sample_index;
    return 1;
}
