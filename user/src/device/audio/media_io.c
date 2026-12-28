#include "device/audio/media_io.h"

#include <limits.h>
#include <string.h>

#include "esp_heap_caps.h"
#if defined(ESP_PLATFORM)
#include "device/storage/sd_card.h"
#else
/* Host-side unit test build (media_m4a) uses no SD driver. */
static inline void sd_card_lock(void) {}
static inline void sd_card_unlock(void) {}
#endif

bool media_io_open(media_io_t *io, const char *path)
{
    if (io == NULL || path == NULL || path[0] == '\0') {
        return false;
    }
    memset(io, 0, sizeof(*io));
    sd_card_lock();
    FILE *fp = fopen(path, "rb");
    sd_card_unlock();
    if (fp == NULL) {
        return false;
    }
    io->fp = fp;

    /* stdio 缓冲只由 CPU 读写，优先 PSRAM，避免播放时占用 16 KiB 内部
       SRAM；PSRAM 不可用时再回退内部 DMA 内存。 */
    uint8_t *buf = (uint8_t *)heap_caps_aligned_alloc(
        64U, MEDIA_IO_BUF_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf == NULL) {
        buf = (uint8_t *)heap_caps_aligned_alloc(
            4U, MEDIA_IO_BUF_BYTES,
            MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    }
    if (buf == NULL) {
        buf = (uint8_t *)heap_caps_aligned_alloc(
            4U, MEDIA_IO_BUF_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (buf != NULL) {
        if (setvbuf(fp, (char *)buf, _IOFBF, MEDIA_IO_BUF_BYTES) == 0) {
            io->buf = buf;
        } else {
            heap_caps_free(buf);
        }
    }
    return true;
}

void media_io_close(media_io_t *io)
{
    if (io == NULL) {
        return;
    }
    if (io->fp != NULL) {
        sd_card_lock();
        fclose(io->fp);
        sd_card_unlock();
        io->fp = NULL;
    }
    if (io->buf != NULL) {
        heap_caps_free(io->buf);
        io->buf = NULL;
    }
}

size_t media_io_read(media_io_t *io, void *out, size_t bytes)
{
    if (io == NULL || io->fp == NULL || out == NULL || bytes == 0U) {
        return 0U;
    }
    sd_card_lock();
    const size_t n = fread(out, 1U, bytes, io->fp);
    sd_card_unlock();
    return n;
}

bool media_io_seek(media_io_t *io, int64_t offset, int whence)
{
    if (io == NULL || io->fp == NULL || offset < (int64_t)LONG_MIN ||
        offset > (int64_t)LONG_MAX) {
        return false;
    }
    sd_card_lock();
    const int rc = fseek(io->fp, (long)offset, whence);
    sd_card_unlock();
    return rc == 0;
}

int64_t media_io_tell(media_io_t *io)
{
    if (io == NULL || io->fp == NULL) {
        return -1;
    }
    sd_card_lock();
    const long pos = ftell(io->fp);
    sd_card_unlock();
    return (pos < 0L) ? -1 : (int64_t)pos;
}
