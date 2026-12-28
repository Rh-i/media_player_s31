/* Single translation unit compiling mackron dr_libs decoders for the media player. */
#include <stddef.h>
#include <stdlib.h>

#include "esp_heap_caps.h"

/* dr_flac 把句柄、4 KiB 位流缓存和解码样本块放在同一分配中；192k/24
   FLAC 的 16384-sample block 约 130-140 KiB。该块放内部 RAM 会把最大
   连续块压到约 31 KiB，挤占 UI/模拟器的内部 RAM 余量；按用户要求放
   外部 PSRAM，内部 RAM 仅在 PSRAM 分配失败时兜底。 */
static void *dr_libs_flac_malloc(size_t size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (p == NULL) {
        p = heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (p == NULL) {
        p = malloc(size);
    }
    return p;
}

#define DRFLAC_MALLOC(sz)   dr_libs_flac_malloc((sz))
#define DRFLAC_REALLOC(p, sz) realloc((p), (sz))
#define DRFLAC_FREE(p)      free((p))

#define DR_FLAC_IMPLEMENTATION
#define DR_MP3_IMPLEMENTATION
#define DR_WAV_IMPLEMENTATION
#include "dr_flac.h"
#include "dr_mp3.h"
#include "dr_wav.h"
