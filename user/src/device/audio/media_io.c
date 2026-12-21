#include "device/audio/media_io.h"

#include <limits.h>
#include <string.h>

#include "esp_heap_caps.h"

bool media_io_open(media_io_t *io, const char *path)
{
    if (io == NULL || path == NULL || path[0] == '\0') {
        return false;
    }
    memset(io, 0, sizeof(*io));
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        return false;
    }
    io->fp = fp;

    uint8_t *buf = (uint8_t *)heap_caps_aligned_alloc(
        4U, MEDIA_IO_BUF_BYTES,
        MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (buf == NULL) {
        buf = (uint8_t *)heap_caps_aligned_alloc(
            4U, MEDIA_IO_BUF_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (buf == NULL) {
        buf = (uint8_t *)heap_caps_aligned_alloc(
            64U, MEDIA_IO_BUF_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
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
        fclose(io->fp);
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
    return fread(out, 1U, bytes, io->fp);
}

bool media_io_seek(media_io_t *io, int64_t offset, int whence)
{
    if (io == NULL || io->fp == NULL || offset < (int64_t)LONG_MIN ||
        offset > (int64_t)LONG_MAX) {
        return false;
    }
    return fseek(io->fp, (long)offset, whence) == 0;
}

int64_t media_io_tell(media_io_t *io)
{
    if (io == NULL || io->fp == NULL) {
        return -1;
    }
    const long pos = ftell(io->fp);
    return (pos < 0L) ? -1 : (int64_t)pos;
}
