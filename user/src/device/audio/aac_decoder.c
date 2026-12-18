/**
 * @file aac_decoder.c
 * @brief FDK-AAC 解码适配层实现（见 aac_decoder.h）。
 *
 * 显式使用 malloc/free（不依赖 PSRAM 阈值策略）；FDK 内部分配由
 * user/components/fdk-aac 编译的 aacdecoder_lib 负责。按用户决定，
 * AAC 可占用较多内部 RAM，不额外限制分配位置。
 */

#include "device/audio/aac_decoder.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "aacdecoder_lib.h"

/* Decoder-side FDK allocations go to PSRAM; the encoder path (CPU1) keeps
   internal RAM for real-time access. Implemented in FDK libSYS. */
extern void FDK_setPsramAlloc(int enable);
#define FDK_DEC_PSRAM(on) FDK_setPsramAlloc((on) ? 1 : 0)

struct aac_decoder {
    HANDLE_AACDECODER handle;
    bool configured;
};

aac_decoder_t *aac_decoder_open(void)
{
    aac_decoder_t *dec = (aac_decoder_t *)calloc(1U, sizeof(*dec));
    if (dec == NULL) {
        return NULL;
    }
    FDK_DEC_PSRAM(1);
    dec->handle = aacDecoder_Open(TT_MP4_ADTS, 1U);
    if (dec->handle == NULL) {
        FDK_DEC_PSRAM(0);
        free(dec);
        return NULL;
    }
    /* 输出统一为 2 声道：单声道复制为双声道，多声道下混到立体声。
       FDK 2.0 的 aacDecoder_DecodeFrame 输出交错 PCM。 */
    if (aacDecoder_SetParam(dec->handle, AAC_PCM_MIN_OUTPUT_CHANNELS, 2) != AAC_DEC_OK ||
        aacDecoder_SetParam(dec->handle, AAC_PCM_MAX_OUTPUT_CHANNELS, 2) != AAC_DEC_OK) {
        aacDecoder_Close(dec->handle);
        FDK_DEC_PSRAM(0);
        dec->handle = NULL;
        free(dec);
        return NULL;
    }
    FDK_DEC_PSRAM(0);
    dec->configured = true;
    return dec;
}

aac_decoder_t *aac_decoder_open_raw(const uint8_t *asc, size_t asc_len)
{
    if (asc == NULL || asc_len == 0U || asc_len > 64U) {
        return NULL;
    }
    aac_decoder_t *dec = (aac_decoder_t *)calloc(1U, sizeof(*dec));
    if (dec == NULL) {
        return NULL;
    }
    FDK_DEC_PSRAM(1);
    dec->handle = aacDecoder_Open(TT_MP4_RAW, 1U);
    if (dec->handle == NULL) {
        FDK_DEC_PSRAM(0);
        free(dec);
        return NULL;
    }
    if (aacDecoder_SetParam(dec->handle, AAC_PCM_MIN_OUTPUT_CHANNELS, 2) != AAC_DEC_OK ||
        aacDecoder_SetParam(dec->handle, AAC_PCM_MAX_OUTPUT_CHANNELS, 2) != AAC_DEC_OK) {
        aacDecoder_Close(dec->handle);
        FDK_DEC_PSRAM(0);
        dec->handle = NULL;
        free(dec);
        return NULL;
    }
    UCHAR *conf[1] = { (UCHAR *)(uintptr_t)asc };
    const UINT lengths[1] = { (UINT)asc_len };
    if (aacDecoder_ConfigRaw(dec->handle, conf, lengths) != AAC_DEC_OK) {
        aacDecoder_Close(dec->handle);
        FDK_DEC_PSRAM(0);
        dec->handle = NULL;
        free(dec);
        return NULL;
    }
    FDK_DEC_PSRAM(0);
    dec->configured = true;
    return dec;
}

void aac_decoder_close(aac_decoder_t *dec)
{
    if (dec == NULL) {
        return;
    }
    if (dec->handle != NULL) {
        FDK_DEC_PSRAM(1);
        aacDecoder_Close(dec->handle);
        FDK_DEC_PSRAM(0);
        dec->handle = NULL;
    }
    free(dec);
}

int aac_decoder_decode(aac_decoder_t *dec,
                       const uint8_t *in, size_t in_len, size_t *consumed,
                       int16_t *pcm_out, size_t max_frames,
                       size_t *frames_out, aac_decoder_info_t *info)
{
    if (consumed != NULL) {
        *consumed = 0U;
    }
    if (frames_out != NULL) {
        *frames_out = 0U;
    }
    if (dec == NULL || !dec->configured || dec->handle == NULL ||
        pcm_out == NULL || max_frames == 0U) {
        return AAC_DECODER_ERR_ARG;
    }
    if (info != NULL) {
        memset(info, 0, sizeof(*info));
        info->channels = 2U;
    }

    size_t fed = 0U;
    if (in != NULL && in_len > 0U) {
        UCHAR *ptr = (UCHAR *)(uintptr_t)in;
        size_t remain = in_len;
        UINT size = (remain > (size_t)UINT32_MAX) ? UINT32_MAX : (UINT)remain;
        UINT valid = size;
        FDK_DEC_PSRAM(1);
        AAC_DECODER_ERROR err = aacDecoder_Fill(dec->handle, &ptr, &size, &valid);
        FDK_DEC_PSRAM(0);
        if (err != AAC_DEC_OK) {
            return AAC_DECODER_ERR_FILL;
        }
        fed = (size_t)(size - valid);
    }
    if (consumed != NULL) {
        *consumed = fed;
    }

    if (max_frames > (size_t)INT_MAX / 2U) {
        return AAC_DECODER_ERR_ARG;
    }
    INT_PCM *out = (INT_PCM *)(void *)pcm_out;
    const INT time_data_size = (INT)(max_frames * 2U);
    FDK_DEC_PSRAM(1);
    AAC_DECODER_ERROR derr = aacDecoder_DecodeFrame(dec->handle, out, time_data_size, 0U);
    FDK_DEC_PSRAM(0);
    if (derr == AAC_DEC_NOT_ENOUGH_BITS) {
        return AAC_DECODER_NEED_MORE;
    }
    if (derr != AAC_DEC_OK) {
        /* 传输同步错误等交给上层决定重同步/丢弃；不要静默输出坏帧。 */
        return AAC_DECODER_ERR_DECODE;
    }

    CStreamInfo *si = aacDecoder_GetStreamInfo(dec->handle);
    if (si == NULL || si->frameSize <= 0 || si->sampleRate <= 0) {
        return AAC_DECODER_ERR_DECODE;
    }
    if ((size_t)si->frameSize > max_frames) {
        return AAC_DECODER_ERR_BUFFER;
    }
    if (frames_out != NULL) {
        *frames_out = (size_t)si->frameSize;
    }
    if (info != NULL) {
        info->sample_rate = (uint32_t)si->sampleRate;
        info->channels = 2U;
        info->frame_samples = (uint32_t)si->frameSize;
    }
    return AAC_DECODER_FRAME;
}
