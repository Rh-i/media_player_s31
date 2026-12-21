#!/usr/bin/env python3
"""Host-side C tests for wired PCM resampling and M4A demuxing.

Compiles the standalone C modules with gcc; skipped when gcc is unavailable.
The M4A demux test additionally requires ffmpeg/ffprobe to generate a sample
file and is skipped if ffmpeg is missing.
"""

from __future__ import annotations

import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
SRC = ROOT / "user" / "src"
AUDIO = SRC / "device" / "audio"

ESP_LOG_H = """\
#pragma once
#include <stdio.h>
#define ESP_LOGE(tag, fmt, ...) do { (void)(tag); } while (0)
#define ESP_LOGW(tag, fmt, ...) do { (void)(tag); } while (0)
#define ESP_LOGI(tag, fmt, ...) do { (void)(tag); } while (0)
"""

ESP_HEAP_H = """\
#pragma once
#include <stdlib.h>
#define MALLOC_CAP_SPIRAM 0
#define MALLOC_CAP_8BIT 0
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_DMA 0
static inline void *heap_caps_calloc(size_t n, size_t s, int caps)
{
    (void)caps;
    return calloc(n, s);
}
static inline void *heap_caps_aligned_alloc(size_t align, size_t size, int caps)
{
    (void)caps;
    void *p = NULL;
    if (align < sizeof(void *)) align = sizeof(void *);
    if (posix_memalign(&p, align, size) != 0) return NULL;
    return p;
}
static inline void heap_caps_free(void *p) { free(p); }
"""


class MediaCoreHostTests(unittest.TestCase):
    def setUp(self) -> None:
        self.gcc = shutil.which("gcc")
        if not self.gcc:
            self.skipTest("gcc not available")
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)
        (self.dir / "esp_log.h").write_text(ESP_LOG_H)
        (self.dir / "esp_heap_caps.h").write_text(ESP_HEAP_H)

    def tearDown(self) -> None:
        if hasattr(self, "tmp"):
            self.tmp.cleanup()

    def test_pcm_resampler_and_bit_conversion(self) -> None:
        harness = self.dir / "resample_test.c"
        harness.write_text(r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "device/audio/pcm_resample.h"

int main(void)
{
    pcm_resampler_t r;
    pcm_resampler_reset(&r);
    int16_t in16[240 * 2];
    for (int i = 0; i < 240; ++i) {
        in16[2 * i] = (int16_t)(i * 100);
        in16[2 * i + 1] = (int16_t)(-i * 100);
    }
    int16_t out16[512 * 2];
    size_t n = pcm_resampler_process(&r, in16, 240, 16, 96000, 48000,
                                     out16, 16, 512);
    assert(n == 120);
    assert(out16[0] == 0 && out16[1] == 0);
    assert(out16[2] == 200 && out16[3] == -200);

    /* 16 -> 24 pad at equal rate */
    pcm_resampler_reset(&r);
    uint8_t out24[512 * 6];
    int16_t two[4] = {100, -100, 200, -200};
    n = pcm_resampler_process(&r, two, 2, 16, 48000, 48000, out24, 24, 512);
    assert(n == 2);
    assert(out24[0] == 0x00 && out24[1] == 0x64 && out24[2] == 0x00);
    assert(out24[3] == 0x00 && out24[4] == 0x9C && out24[5] == 0xFF);
    assert(out24[6] == 0x00 && out24[7] == 0xC8 && out24[8] == 0x00);

    /* 24 -> 16 down-convert */
    pcm_resampler_reset(&r);
    uint8_t in24[6] = {0x00, 0x64, 0x00, 0x00, 0x9C, 0xFF};
    int16_t out16b[4];
    n = pcm_resampler_process(&r, in24, 1, 24, 48000, 48000, out16b, 16, 4);
    assert(n == 1);
    assert(out16b[0] == 100 && out16b[1] == -100);

    printf("resample ok\n");
    return 0;
}
""")
        exe = self.dir / "resample_test"
        subprocess.run(
            [self.gcc, "-O2", "-I", str(SRC), str(harness),
             str(AUDIO / "pcm_resample.c"), "-o", str(exe)],
            check=True, capture_output=True, text=True)
        out = subprocess.run([str(exe)], check=True, capture_output=True, text=True)
        self.assertIn("resample ok", out.stdout)

    def test_m4a_demux_ffmpeg_sample(self) -> None:
        ffmpeg = shutil.which("ffmpeg")
        if not ffmpeg:
            self.skipTest("ffmpeg not available")
        m4a = self.dir / "test.m4a"
        subprocess.run(
            [ffmpeg, "-hide_banner", "-loglevel", "error", "-y",
             "-f", "lavfi", "-i",
             "sine=frequency=1000:sample_rate=44100:duration=0.5",
             "-ac", "2", "-c:a", "aac", "-b:a", "128k", str(m4a)],
            check=True, capture_output=True, text=True)
        harness = self.dir / "m4a_test.c"
        harness.write_text(r"""
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "device/audio/media_m4a.h"
int main(int argc, char **argv)
{
    (void)argc;
    media_m4a_t *m = media_m4a_open(argv[1]);
    assert(m != NULL);
    media_m4a_info_t info;
    assert(media_m4a_get_info(m, &info));
    assert(info.sample_rate == 44100 && info.channels == 2);
    assert(info.asc_len >= 2 && info.sample_count > 0);
    uint8_t buf[16384];
    size_t len = 0, frames = 0, total = 0;
    int rc;
    while ((rc = media_m4a_read_frame(m, buf, sizeof(buf), &len)) == 1) {
        assert(len > 0 && len <= sizeof(buf));
        ++frames;
        total += len;
    }
    assert(rc == 0);
    assert(frames == info.sample_count);
    assert(total > 0);
    media_m4a_close(m);
    assert(media_m4a_open("/nonexistent/file.m4a") == NULL);
    printf("m4a ok frames=%zu bytes=%zu\n", frames, total);
    return 0;
}
""")
        exe = self.dir / "m4a_test"
        subprocess.run(
            [self.gcc, "-O2", "-I", str(self.dir), "-I", str(SRC),
             str(harness), str(AUDIO / "media_m4a.c"),
             str(AUDIO / "media_io.c"), "-o", str(exe)],
            check=True, capture_output=True, text=True)
        out = subprocess.run([str(exe), str(m4a)], check=True,
                             capture_output=True, text=True)
        self.assertIn("m4a ok", out.stdout)


if __name__ == "__main__":
    unittest.main()
