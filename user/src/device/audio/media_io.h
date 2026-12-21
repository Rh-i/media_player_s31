/**
 * @file media_io.h
 * @brief Buffered stdio wrapper for SD-card media files.
 *
 * picolibc's default stdio buffer is only 128 bytes, so a 1440-byte WAV read
 * turns into many small VFS/FatFS/SD single-sector transactions (~3 ms each
 * on the target card).  A 16 KiB DMA-friendly buffer lets FatFS issue
 * multi-sector reads and keeps the decode task well under real time.
 */

#ifndef USBPODS_MEDIA_IO_H
#define USBPODS_MEDIA_IO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MEDIA_IO_BUF_BYTES 16384U

typedef struct {
    FILE    *fp;
    uint8_t *buf;
} media_io_t;

bool media_io_open(media_io_t *io, const char *path);
void media_io_close(media_io_t *io);
size_t media_io_read(media_io_t *io, void *out, size_t bytes);
bool media_io_seek(media_io_t *io, int64_t offset, int whence);
int64_t media_io_tell(media_io_t *io);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_MEDIA_IO_H */
