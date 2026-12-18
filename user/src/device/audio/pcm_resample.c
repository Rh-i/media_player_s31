/**
 * @file pcm_resample.c
 * @brief 有状态立体声 PCM 重采样与位深转换实现。
 */

#include "device/audio/pcm_resample.h"

#include <string.h>

#define Q16_ONE 0x10000U

void pcm_resampler_reset(pcm_resampler_t *r)
{
    if (r == NULL) {
        return;
    }
    memset(r, 0, sizeof(*r));
}

size_t pcm_resampler_out_cap(size_t in_frames, uint32_t in_rate, uint32_t out_rate)
{
    if (in_frames == 0U || in_rate == 0U || out_rate == 0U) {
        return 0U;
    }
    if (in_rate == out_rate) {
        return in_frames;
    }
    /* 线性插值每输出帧消耗 step=in/out 个源帧；上采样比例再留 2 帧余量。 */
    return (size_t)(((uint64_t)in_frames * out_rate + in_rate - 1U) / in_rate) + 2U;
}

static inline void store_frame_s16(int16_t *p, size_t i, int32_t l, int32_t r)
{
    int32_t ls = l >> 16;
    int32_t rs = r >> 16;
    if (ls > 32767) ls = 32767;
    if (ls < -32768) ls = -32768;
    if (rs > 32767) rs = 32767;
    if (rs < -32768) rs = -32768;
    p[2U * i] = (int16_t)ls;
    p[2U * i + 1U] = (int16_t)rs;
}

static inline void store_frame_s24(uint8_t *p, size_t i, int32_t l, int32_t r)
{
    uint8_t *q = p + 6U * i;
    uint32_t ul = ((uint32_t)l) >> 8;
    uint32_t ur = ((uint32_t)r) >> 8;
    q[0] = (uint8_t)(ul & 0xFFU);
    q[1] = (uint8_t)((ul >> 8) & 0xFFU);
    q[2] = (uint8_t)((ul >> 16) & 0xFFU);
    q[3] = (uint8_t)(ur & 0xFFU);
    q[4] = (uint8_t)((ur >> 8) & 0xFFU);
    q[5] = (uint8_t)((ur >> 16) & 0xFFU);
}

static inline void load_frame(const void *in, size_t i, uint8_t in_bits,
                              int32_t *l, int32_t *r)
{
    if (in_bits == 24U) {
        const uint8_t *q = (const uint8_t *)in + 6U * i;
        const uint32_t ul = (uint32_t)q[0] | ((uint32_t)q[1] << 8) | ((uint32_t)q[2] << 16);
        const uint32_t ur = (uint32_t)q[3] | ((uint32_t)q[4] << 8) | ((uint32_t)q[5] << 16);
        /* 左对齐到 32-bit：低 8 位补 0，同时得到 sign-extended int32。 */
        *l = (int32_t)(ul << 8);
        *r = (int32_t)(ur << 8);
    } else {
        const int16_t *p = (const int16_t *)in;
        *l = (int32_t)p[2U * i] << 16;
        *r = (int32_t)p[2U * i + 1U] << 16;
    }
}

static inline void store_frame(void *out, size_t i, uint8_t out_bits,
                               int32_t l, int32_t r)
{
    if (out_bits == 24U) {
        store_frame_s24((uint8_t *)out, i, l, r);
    } else {
        store_frame_s16((int16_t *)out, i, l, r);
    }
}

static inline int32_t interp(int32_t a, int32_t b, uint32_t phase)
{
    int64_t diff = (int64_t)b - (int64_t)a;
    int64_t v = (int64_t)a + ((diff * (int64_t)phase) >> 16);
    if (v > INT32_MAX) v = INT32_MAX;
    if (v < INT32_MIN) v = INT32_MIN;
    return (int32_t)v;
}

static size_t process_direct(const void *in, size_t in_frames, uint8_t in_bits,
                             void *out, uint8_t out_bits, size_t out_cap)
{
    if (in_frames > out_cap) {
        in_frames = out_cap;
    }
    if (in_bits == out_bits) {
        if (in_bits == 24U) {
            memcpy(out, in, in_frames * 6U);
        } else {
            memcpy(out, in, in_frames * 4U);
        }
        return in_frames;
    }
    for (size_t i = 0U; i < in_frames; ++i) {
        int32_t l, r;
        load_frame(in, i, in_bits, &l, &r);
        store_frame(out, i, out_bits, l, r);
    }
    return in_frames;
}

size_t pcm_resampler_process(pcm_resampler_t *r,
                             const void *in, size_t in_frames, uint8_t in_bits,
                             uint32_t in_rate, uint32_t out_rate,
                             void *out, uint8_t out_bits, size_t out_cap)
{
    if (r == NULL || in == NULL || out == NULL || in_frames == 0U || out_cap == 0U ||
        in_rate == 0U || out_rate == 0U ||
        (in_bits != 16U && in_bits != 24U) ||
        (out_bits != 16U && out_bits != 24U)) {
        return 0U;
    }
    if (in_rate == out_rate) {
        /* 同采样率直接位深转换；清掉旧插值状态，避免模式切换残留。 */
        if (r->in_rate != in_rate || r->out_rate != out_rate ||
            r->in_bits != in_bits || r->out_bits != out_bits) {
            pcm_resampler_reset(r);
            r->in_rate = in_rate;
            r->out_rate = out_rate;
            r->in_bits = in_bits;
            r->out_bits = out_bits;
        }
        r->have_prev = false;
        r->phase = 0U;
        return process_direct(in, in_frames, in_bits, out, out_bits, out_cap);
    }

    if (r->in_rate != in_rate || r->out_rate != out_rate ||
        r->in_bits != in_bits || r->out_bits != out_bits) {
        pcm_resampler_reset(r);
        r->in_rate = in_rate;
        r->out_rate = out_rate;
        r->in_bits = in_bits;
        r->out_bits = out_bits;
        const uint64_t step = ((uint64_t)in_rate << 16) / out_rate;
        r->step = (step == 0U) ? 1U : (uint32_t)step;
    }

    size_t pos = 0U;
    for (size_t i = 0U; i < in_frames; ++i) {
        int32_t cl, cr;
        load_frame(in, i, in_bits, &cl, &cr);
        if (!r->have_prev) {
            r->prev[0] = cl;
            r->prev[1] = cr;
            r->have_prev = true;
            continue;
        }
        while (r->phase < Q16_ONE && pos < out_cap) {
            const int32_t l = interp(r->prev[0], cl, r->phase);
            const int32_t rr = interp(r->prev[1], cr, r->phase);
            store_frame(out, pos, out_bits, l, rr);
            ++pos;
            r->phase += r->step;
        }
        /* 若 out_cap 不足，仍需推进状态避免下一块永远卡在旧相位。 */
        while (r->phase < Q16_ONE) {
            r->phase += r->step;
        }
        r->phase -= Q16_ONE;
        r->prev[0] = cl;
        r->prev[1] = cr;
    }
    return pos;
}
