/**
 * @file console_cmd_media.c
 * @brief 媒体播放器外设 bring-up 命令（SD/I2S/UART1/旋钮编码器）。
 *
 * 这些命令用于屏幕/UI 驱动接入前逐项验证硬件；后续音源/路由任务会复用
 * 同一批 device 模块。控制台仍走 HUSB CDC。
 */

#include "console_internal.h"
#include "console.h"

#include <dirent.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "device/audio/audio_route.h"
#include "device/audio/i2s_in.h"
#include "device/audio/i2s_input_route.h"
#include "device/audio/i2s_out.h"
#include "device/audio/media_decoder.h"
#include "device/audio/media_player.h"
#include "device/audio/usb_wired_route.h"
#include "device/bt/btstack_avdtp_source.h"
#include "device/input/rotary_encoder.h"
#include "device/storage/sd_card.h"
#include "device/uart/uart_ext.h"
#include "device/usb/uac2.h"
#include "device/usb/usb_msc.h"
#include "esp_attr.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MEDIA_PATH_MAX 160

static void make_sd_path(const char *arg, char *out, size_t out_len)
{
    if (arg == NULL || arg[0] == '\0') {
        snprintf(out, out_len, "%s", sd_card_mount_point());
    } else if (arg[0] == '/') {
        snprintf(out, out_len, "%s", arg);
    } else {
        snprintf(out, out_len, "%s/%s", sd_card_mount_point(), arg);
    }
}

static bool parse_path_arg(const char *text, char *path, size_t path_len, const char **rest)
{
    if (text == NULL) {
        return false;
    }
    while (*text == ' ') {
        ++text;
    }
    size_t n = 0U;
    if (*text == '"') {
        ++text;
        while (*text != '\0' && *text != '"') {
            if (n + 1U < path_len) {
                path[n++] = *text;
            }
            ++text;
        }
        if (*text != '"') {
            return false;
        }
        ++text;
    } else {
        while (*text != '\0' && *text != ' ') {
            if (n + 1U < path_len) {
                path[n++] = *text;
            }
            ++text;
        }
    }
    path[n] = '\0';
    if (rest != NULL) {
        *rest = text;
    }
    return n > 0U;
}

static bool parse_two_ints(const char *text, long *a, long *b)
{
    char extra = '\0';
    if (sscanf(text, "%ld %ld %c", a, b, &extra) != 2) {
        return false;
    }
    return true;
}

static bool parse_u32_arg(const char *text, uint32_t *out)
{
    char *end = NULL;
    unsigned long v;
    if (text == NULL || *text == '\0') {
        return false;
    }
    v = strtoul(text, &end, 10);
    if (end == text || *end != '\0' || v < 8000UL || v > 192000UL) {
        return false;
    }
    *out = (uint32_t)v;
    return true;
}

static bool parse_bits_arg(const char *text, uint8_t *out)
{
    long bits = 0;
    if (!console_parse_int(text, 16L, 24L, &bits) || (bits != 16L && bits != 24L)) {
        return false;
    }
    *out = (uint8_t)bits;
    return true;
}

static void media_sd_cmd(const char *line)
{
    if (strcmp(line, "sd") == 0 || strcmp(line, "sd stat") == 0) {
        console_printf("SD mounted=%u mount=%s err=%s\r\n",
                       sd_card_is_mounted() ? 1U : 0U,
                       sd_card_mount_point(), sd_card_last_error());
        return;
    }
    if (strcmp(line, "sd mount") == 0) {
        if (sd_card_mount()) {
            console_printf("OK sd mount %s\r\n", sd_card_mount_point());
        } else {
            console_printf("ERR sd mount %s\r\n", sd_card_last_error());
        }
        return;
    }
    if (strcmp(line, "sd umount") == 0) {
        sd_card_unmount();
        console_out("OK sd umount\r\n");
        return;
    }
    if (strncmp(line, "sd ls", 5) == 0 && (line[5] == '\0' || line[5] == ' ')) {
        if (!sd_card_is_mounted()) {
            console_out("ERR sd not mounted\r\n");
            return;
        }
        char path[MEDIA_PATH_MAX];
        make_sd_path((line[5] == ' ') ? line + 6 : NULL, path, sizeof(path));
        sd_card_lock();
        DIR *dir = opendir(path);
        if (dir == NULL) {
            sd_card_unlock();
            console_printf("ERR sd ls %s\r\n", path);
            return;
        }
        struct dirent *ent;
        unsigned count = 0U;
        while ((ent = readdir(dir)) != NULL) {
            if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
                continue;
            }
            char full[512];
            snprintf(full, sizeof(full), "%s/%s", path, ent->d_name);
            struct stat st;
            bool is_dir = (ent->d_type == DT_DIR);
            long long size = 0;
            if (stat(full, &st) == 0) {
                is_dir = S_ISDIR(st.st_mode);
                size = is_dir ? 0 : (long long)st.st_size;
            }
            console_printf("SD_ENT type=%c size=%lld path=%s\r\n",
                           is_dir ? 'D' : 'F', size, full);
            if (++count >= 64U) {
                break;
            }
        }
        closedir(dir);
        sd_card_unlock();
        console_printf("SD_LS count=%u path=%s\r\n", count, path);
        return;
    }
    if (strncmp(line, "sd cat ", 7) == 0) {
        if (!sd_card_is_mounted()) {
            console_out("ERR sd not mounted\r\n");
            return;
        }
        char path[MEDIA_PATH_MAX];
        char file_arg[MEDIA_PATH_MAX];
        const char *rest = NULL;
        if (!parse_path_arg(line + 7, file_arg, sizeof(file_arg), &rest)) {
            console_out("ERR sd cat <file> [offset] [bytes]\r\n");
            return;
        }
        unsigned long offset = 0UL;
        unsigned long max_bytes = 64UL;
        while (*rest == ' ') {
            ++rest;
        }
        if (*rest != '\0') {
            char *end = NULL;
            offset = strtoul(rest, &end, 10);
            if (end == rest || (*end != '\0' && *end != ' ')) {
                console_out("ERR sd cat offset\r\n");
                return;
            }
            rest = end;
            while (*rest == ' ') {
                ++rest;
            }
            if (*rest != '\0') {
                max_bytes = strtoul(rest, &end, 10);
                if (end == rest || *end != '\0') {
                    console_out("ERR sd cat length\r\n");
                    return;
                }
            }
        }
        if (max_bytes == 0UL) {
            max_bytes = 1UL;
        }
        if (max_bytes > 512UL) {
            max_bytes = 512UL;
        }
        make_sd_path(file_arg, path, sizeof(path));
        sd_card_lock();
        FILE *f = fopen(path, "rb");
        if (f == NULL) {
            sd_card_unlock();
            console_printf("ERR sd cat open %s\r\n", path);
            return;
        }
        if (fseek(f, 0, SEEK_END) != 0) {
            fclose(f);
            sd_card_unlock();
            console_out("ERR sd cat seek\r\n");
            return;
        }
        long file_size = ftell(f);
        if (file_size < 0) {
            file_size = 0;
        }
        if (offset > (unsigned long)file_size) {
            offset = (unsigned long)file_size;
        }
        if (fseek(f, (long)offset, SEEK_SET) != 0) {
            fclose(f);
            sd_card_unlock();
            console_out("ERR sd cat seek\r\n");
            return;
        }
        static EXT_RAM_BSS_ATTR uint8_t buf[512];
        size_t n = fread(buf, 1U, (size_t)max_bytes, f);
        fclose(f);
        sd_card_unlock();
        console_printf("SD_CAT offset=%lu n=%u size=%ld path=%s\r\n",
                       offset, (unsigned)n, file_size, path);
        char hex[3U * 16U + 1U];
        for (size_t off = 0U; off < n; off += 16U) {
            size_t chunk = n - off;
            if (chunk > 16U) chunk = 16U;
            for (size_t i = 0U; i < chunk; ++i) {
                snprintf(&hex[i * 3U], 4U, "%02X ", buf[off + i]);
            }
            console_printf("SD_HEX off=%lu: %s\r\n",
                           offset + (unsigned long)off, hex);
        }
        return;
    }
    if (strncmp(line, "sd write ", 9) == 0) {
        if (!sd_card_is_mounted()) {
            console_out("ERR sd not mounted\r\n");
            return;
        }
        /* HUSB MSC 活跃时 FAT 由主机独占；设备侧再写会与主机缓存互相覆盖。 */
        if (usb_msc_host_active()) {
            console_out("ERR sd write busy: USB host mounted\r\n");
            return;
        }
        char file_arg[MEDIA_PATH_MAX];
        char path[MEDIA_PATH_MAX];
        const char *sp = strchr(line + 9, ' ');
        if (sp == NULL || sp == line + 9) {
            console_out("ERR sd write <file> <text>\r\n");
            return;
        }
        size_t flen = (size_t)(sp - (line + 9));
        if (flen >= sizeof(file_arg)) flen = sizeof(file_arg) - 1U;
        memcpy(file_arg, line + 9, flen);
        file_arg[flen] = '\0';
        make_sd_path(file_arg, path, sizeof(path));
        sd_card_lock();
        FILE *f = fopen(path, "w");
        if (f == NULL) {
            sd_card_unlock();
            console_printf("ERR sd write open %s\r\n", path);
            return;
        }
        const char *text = sp + 1;
        size_t n = strlen(text);
        fwrite(text, 1U, n, f);
        fputc('\n', f);
        fclose(f);
        sd_card_unlock();
        console_printf("OK sd write %s %u bytes\r\n", path, (unsigned)(n + 1U));
        return;
    }
    console_out("ERR sd [mount|umount|ls|cat|write]\r\n");
}

static void media_player_stop_wait(void)
{
    media_player_stats_t st;
    media_player_get_stats(&st);
    if (!st.active) {
        return;
    }
    (void)media_player_request_stop();
    for (int i = 0; i < 50; ++i) {
        vTaskDelay(pdMS_TO_TICKS(10));
        media_player_get_stats(&st);
        if (!st.active) {
            break;
        }
    }
}

static void i2s_route_activate(void)
{
    media_player_stop_wait();
    usb_wired_route_clear();
    if (i2s_out_is_running()) {
        i2s_out_stop();
    }
    audio_route_i2s_set_playing(true);
    audio_route_source_select(AUDIO_ROUTE_SOURCE_I2S);
    if (audio_route_sink() == AUDIO_ROUTE_SINK_BT) {
        a2dp_source_push_pcm_reset();
        usbpods_source_stream_start();
    }
}

static void i2s_route_deactivate(void)
{
    audio_route_i2s_set_playing(false);
    i2s_input_route_release();
}

static void media_i2s_cmd(const char *line)
{
    if (strcmp(line, "i2s in stat") == 0 || strcmp(line, "i2s in") == 0) {
        uint32_t routed = 0U, route_err = 0U;
        i2s_input_route_get_stats(&routed, &route_err);
        console_printf("I2S_IN running=%u rate=%lu bits=%u role=%s bytes=%lu frames=%lu routed=%lu route_err=%lu\r\n",
                       i2s_in_is_running() ? 1U : 0U,
                       (unsigned long)i2s_in_rate(), (unsigned)i2s_in_bits(),
                       (i2s_in_role() == I2S_IN_ROLE_SLAVE) ? "slave" : "master",
                       (unsigned long)i2s_in_bytes_read(),
                       (unsigned long)i2s_in_frames_read(),
                       (unsigned long)routed, (unsigned long)route_err);
        return;
    }
    if (strncmp(line, "i2s in role ", 12) == 0) {
        const char *arg = line + 12;
        i2s_in_role_t role;
        if (strcmp(arg, "master") == 0) {
            role = I2S_IN_ROLE_MASTER;
        } else if (strcmp(arg, "slave") == 0) {
            role = I2S_IN_ROLE_SLAVE;
        } else {
            console_out("ERR i2s in role master|slave\r\n");
            return;
        }
        uint32_t rate = i2s_in_is_running() ? i2s_in_rate() : 48000U;
        uint8_t bits = i2s_in_is_running() ? i2s_in_bits() : 16U;
        if (i2s_in_start(rate, bits, role)) {
            i2s_route_activate();
            console_printf("OK i2s in role %s\r\n", arg);
        } else {
            console_out("ERR i2s in role\r\n");
        }
        return;
    }
    if (strncmp(line, "i2s in fmt ", 11) == 0) {
        char rate_s[24], bits_s[24];
        if (sscanf(line + 11, "%23s %23s", rate_s, bits_s) != 2) {
            console_out("ERR i2s in fmt <rate> <16|24>\r\n");
            return;
        }
        uint32_t rate = 0U;
        uint8_t bits = 0U;
        if (!parse_u32_arg(rate_s, &rate) || !parse_bits_arg(bits_s, &bits)) {
            console_out("ERR i2s in fmt <rate> <16|24>\r\n");
            return;
        }
        if (i2s_in_start(rate, bits, i2s_in_role())) {
            i2s_route_activate();
            console_printf("OK i2s in fmt %lu %u\r\n",
                           (unsigned long)rate, (unsigned)bits);
        } else {
            console_out("ERR i2s in fmt\r\n");
        }
        return;
    }
    if (strncmp(line, "i2s in start ", 13) == 0) {
        char rate_s[24], bits_s[24], role_s[16];
        if (sscanf(line + 13, "%23s %23s %15s", rate_s, bits_s, role_s) != 3) {
            console_out("ERR i2s in start <rate> <16|24> <master|slave>\r\n");
            return;
        }
        uint32_t rate = 0U;
        uint8_t bits = 0U;
        i2s_in_role_t role;
        if (!parse_u32_arg(rate_s, &rate) || !parse_bits_arg(bits_s, &bits)) {
            console_out("ERR i2s in start args\r\n");
            return;
        }
        if (strcmp(role_s, "master") == 0) {
            role = I2S_IN_ROLE_MASTER;
        } else if (strcmp(role_s, "slave") == 0) {
            role = I2S_IN_ROLE_SLAVE;
        } else {
            console_out("ERR i2s in start role\r\n");
            return;
        }
        if (i2s_in_start(rate, bits, role)) {
            i2s_route_activate();
            console_printf("OK i2s in start %lu %u %s\r\n",
                           (unsigned long)rate, (unsigned)bits, role_s);
        } else {
            console_out("ERR i2s in start\r\n");
        }
        return;
    }
    if (strncmp(line, "i2s in sync ", 12) == 0) {
        char rate_s[24], bits_s[24], role_s[16], timeout_s[16] = {0};
        if (sscanf(line + 12, "%23s %23s %15s %15s", rate_s, bits_s, role_s, timeout_s) < 3) {
            console_out("ERR i2s in sync <rate> <16|24> <master|slave> [timeout_ms]\r\n");
            return;
        }
        uint32_t rate = 0U;
        uint8_t bits = 0U;
        if (!parse_u32_arg(rate_s, &rate) || !parse_bits_arg(bits_s, &bits)) {
            console_out("ERR i2s in sync args\r\n");
            return;
        }
        if (strcmp(role_s, "master") != 0 && strcmp(role_s, "slave") != 0) {
            console_out("ERR i2s in sync role\r\n");
            return;
        }
        long timeout = 800L;
        if (timeout_s[0] != '\0' && !console_parse_int(timeout_s, 50L, 5000L, &timeout)) {
            console_out("ERR i2s in sync timeout\r\n");
            return;
        }
        if (!uart_ext_is_ready()) {
            console_out("ERR uart1 not ready\r\n");
            return;
        }
        char reply[96] = {0};
        const bool ok = uart_ext_request_i2s_format(rate, bits, role_s,
                                                    (uint32_t)timeout, reply, sizeof(reply));
        console_printf("I2S_SYNC ok=%u rate=%lu bits=%u role=%s reply=%s\r\n",
                       ok ? 1U : 0U, (unsigned long)rate, (unsigned)bits, role_s, reply);
        if (!ok) {
            console_printf("ERR i2s in sync reply=%s\r\n", reply);
            return;
        }
        media_player_stop_wait();
        i2s_in_stop();
        i2s_route_deactivate();
        i2s_in_role_t role = (strcmp(role_s, "master") == 0) ? I2S_IN_ROLE_MASTER : I2S_IN_ROLE_SLAVE;
        if (i2s_in_start(rate, bits, role)) {
            i2s_route_activate();
            console_printf("OK i2s in sync %lu %u %s\r\n",
                           (unsigned long)rate, (unsigned)bits, role_s);
        } else {
            console_out("ERR i2s in start after sync\r\n");
        }
        return;
    }
    if (strcmp(line, "i2s in stop") == 0) {
        i2s_route_deactivate();
        i2s_in_stop();
        console_out("OK i2s in stop\r\n");
        return;
    }
    if (strncmp(line, "i2s in read", 11) == 0 && (line[11] == '\0' || line[11] == ' ')) {
        if (!i2s_in_is_running()) {
            console_out("ERR i2s in not running\r\n");
            return;
        }
        int16_t buf16[64U * 2U];
        uint8_t buf24[64U * 6U];
        size_t frames;
        if (i2s_in_bits() == 16U) {
            frames = i2s_in_read(buf16, 64U, 100U);
            int32_t peak = 0;
            for (size_t i = 0U; i < frames * 2U; ++i) {
                int32_t v = buf16[i] < 0 ? -(int32_t)buf16[i] : (int32_t)buf16[i];
                if (v > peak) peak = v;
            }
            console_printf("I2S_IN_READ frames=%u peak=%ld samples=",
                           (unsigned)frames, (long)peak);
            for (size_t i = 0U; i < frames * 2U && i < 8U; ++i) {
                console_printf("%d ", (int)buf16[i]);
            }
            console_out("\r\n");
        } else {
            frames = i2s_in_read_s24(buf24, 64U, 100U);
            int32_t peak = 0;
            for (size_t i = 0U; i < frames * 2U; ++i) {
                const uint8_t *p = &buf24[i * 3U];
                int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16));
                if ((v & 0x800000) != 0) v |= ~0xFFFFFF;
                if (v < 0) v = -v;
                if (v > peak) peak = v;
            }
            console_printf("I2S_IN_READ frames=%u peak24=%ld\r\n",
                           (unsigned)frames, (long)peak);
        }
        return;
    }
    if (strcmp(line, "i2s out stat") == 0 || strcmp(line, "i2s out") == 0) {
        console_printf("I2S_OUT running=%u rate=%lu bits=%u vol=%u bytes=%lu\r\n",
                       i2s_out_is_running() ? 1U : 0U,
                       (unsigned long)i2s_out_rate(), (unsigned)i2s_out_bits(),
                       (unsigned)i2s_out_volume(),
                       (unsigned long)i2s_out_bytes_written());
        return;
    }
    if (strncmp(line, "i2s out fmt ", 12) == 0) {
        char rate_s[24], bits_s[24];
        if (sscanf(line + 12, "%23s %23s", rate_s, bits_s) != 2) {
            console_out("ERR i2s out fmt <rate> <16|24>\r\n");
            return;
        }
        uint32_t rate = 0U;
        uint8_t bits = 0U;
        if (!parse_u32_arg(rate_s, &rate) || !parse_bits_arg(bits_s, &bits)) {
            console_out("ERR i2s out fmt <rate> <16|24>\r\n");
            return;
        }
        if (i2s_out_start(rate, bits)) {
            console_printf("OK i2s out fmt %lu %u\r\n",
                           (unsigned long)rate, (unsigned)bits);
        } else {
            console_out("ERR i2s out fmt\r\n");
        }
        return;
    }
    if (strcmp(line, "i2s out stop") == 0) {
        i2s_out_stop();
        console_out("OK i2s out stop\r\n");
        return;
    }
    if (strncmp(line, "i2s out vol ", 12) == 0) {
        long vol = 0;
        if (!console_parse_int(line + 12, 0L, 100L, &vol)) {
            console_out("ERR i2s out vol 0-100\r\n");
            return;
        }
        i2s_out_set_volume((uint8_t)vol);
        console_printf("OK i2s out vol %ld\r\n", vol);
        return;
    }
    if (strncmp(line, "i2s out tone ", 13) == 0) {
        long freq = 0, ms = 0;
        if (!parse_two_ints(line + 13, &freq, &ms) ||
            freq < 20L || freq > 20000L || ms < 10L || ms > 3000L) {
            console_out("ERR i2s out tone <20-20000> <10-3000>\r\n");
            return;
        }
        if (!i2s_out_is_running()) {
            if (!i2s_out_start(48000U, 16U)) {
                console_out("ERR i2s out start\r\n");
                return;
            }
        }
        const uint32_t rate = i2s_out_rate();
        const uint8_t bits = i2s_out_bits();
        const size_t total = (size_t)(((uint64_t)rate * (uint64_t)ms) / 1000ULL);
        static EXT_RAM_BSS_ATTR int16_t buf[240U * 2U];
        const float step = 2.0f * 3.14159265f * (float)freq / (float)rate;
        float phase = 0.0f;
        size_t done = 0U;
        bool ok = true;
        while (done < total) {
            size_t n = total - done;
            if (n > 240U) n = 240U;
            for (size_t i = 0U; i < n; ++i) {
                int16_t s = (int16_t)(sinf(phase) * 8000.0f);
                buf[i * 2U] = s;
                buf[i * 2U + 1U] = s;
                phase += step;
                if (phase > 6.2831853f) phase -= 6.2831853f;
            }
            if (!i2s_out_write_s16(buf, n, 1000U)) {
                ok = false;
                break;
            }
            done += n;
        }
        console_printf("%s i2s out tone %ldHz %ldms rate=%lu bits=%u\r\n",
                       ok ? "OK" : "ERR", freq, ms,
                       (unsigned long)rate, (unsigned)bits);
        return;
    }
    if (strncmp(line, "i2s loop ", 9) == 0) {
        char rate_s[24], bits_s[24], ms_s[24];
        if (sscanf(line + 9, "%23s %23s %23s", rate_s, bits_s, ms_s) != 3) {
            console_out("ERR i2s loop <rate> <16|24> <20-1000>\r\n");
            return;
        }
        uint32_t rate = 0U, ms = 0U;
        uint8_t bits = 0U;
        if (!parse_u32_arg(rate_s, &rate) || !parse_bits_arg(bits_s, &bits)) {
            console_out("ERR i2s loop args\r\n");
            return;
        }
        long ms_l = 0;
        if (!console_parse_int(ms_s, 20L, 1000L, &ms_l)) {
            console_out("ERR i2s loop ms 20-1000\r\n");
            return;
        }
        ms = (uint32_t)ms_l;
        if (!i2s_in_start(rate, bits, I2S_IN_ROLE_SLAVE) ||
            !i2s_out_start(rate, bits)) {
            console_out("ERR i2s loop start\r\n");
            return;
        }
        const size_t total = (size_t)(((uint64_t)rate * (uint64_t)ms) / 1000ULL);
        static EXT_RAM_BSS_ATTR int16_t write_buf[60U * 2U];
        static EXT_RAM_BSS_ATTR uint8_t read24[60U * 6U];
        static EXT_RAM_BSS_ATTR int16_t read16[60U * 2U];
        const float step = 2.0f * 3.14159265f * 1000.0f / (float)rate;
        float phase = 0.0f;
        size_t written = 0U, received = 0U;
        int32_t peak = 0;
        bool ok = true;
        while (received < total) {
            size_t n = total - written;
            if (n > 60U) n = 60U;
            if (n > 0U) {
                for (size_t i = 0U; i < n; ++i) {
                    int16_t s = (int16_t)(sinf(phase) * 8000.0f);
                    write_buf[i * 2U] = s;
                    write_buf[i * 2U + 1U] = s;
                    phase += step;
                    if (phase > 6.2831853f) phase -= 6.2831853f;
                }
                if (!i2s_out_write_s16(write_buf, n, 200U)) {
                    ok = false;
                    break;
                }
                written += n;
            }
            size_t got;
            if (bits == 16U) {
                got = i2s_in_read(read16, 60U, 50U);
                for (size_t i = 0U; i < got * 2U; ++i) {
                    int32_t v = read16[i] < 0 ? -(int32_t)read16[i] : (int32_t)read16[i];
                    if (v > peak) peak = v;
                }
            } else {
                got = i2s_in_read_s24(read24, 60U, 50U);
                for (size_t i = 0U; i < got * 2U; ++i) {
                    const uint8_t *p = &read24[i * 3U];
                    int32_t v = (int32_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16));
                    if ((v & 0x800000) != 0) v |= ~0xFFFFFF;
                    if (v < 0) v = -v;
                    if (v > peak) peak = v;
                }
            }
            received += got;
            if (got == 0U && written >= total) {
                break;
            }
        }
        i2s_in_stop();
        i2s_out_stop();
        console_printf("%s i2s loop rx_frames=%u tx_frames=%u peak=%ld\r\n",
                       (ok && received > 0U) ? "OK" : "ERR",
                       (unsigned)received, (unsigned)written, (long)peak);
        return;
    }
    console_out("ERR i2s [in|out|loop]\r\n");
}

static void media_uart_cmd(const char *line)
{
    if (strcmp(line, "uart1") == 0 || strcmp(line, "uart1 stat") == 0) {
        console_printf("UART1 ready=%u baud=%lu tx_bytes=%lu rx_bytes=%lu\r\n",
                       uart_ext_is_ready() ? 1U : 0U,
                       (unsigned long)uart_ext_baud(),
                       (unsigned long)uart_ext_tx_bytes(),
                       (unsigned long)uart_ext_rx_bytes());
        return;
    }
    if (strncmp(line, "uart1 init", 10) == 0) {
        uint32_t baud = 115200U;
        if (line[10] == ' ') {
            char *bend = NULL;
            unsigned long bv = strtoul(line + 11, &bend, 10);
            if (bend == line + 11 || *bend != '\0' || bv < 1200UL || bv > 921600UL) {
                console_out("ERR uart1 init [baud]\r\n");
                return;
            }
            baud = (uint32_t)bv;
        }
        if (uart_ext_init(baud)) {
            console_printf("OK uart1 init %lu\r\n", (unsigned long)baud);
        } else {
            console_out("ERR uart1 init\r\n");
        }
        return;
    }
    if (strncmp(line, "uart1 send ", 11) == 0) {
        if (!uart_ext_is_ready()) {
            console_out("ERR uart1 not ready\r\n");
            return;
        }
        const char *text = line + 11;
        int n = uart_ext_write(text, strlen(text));
        console_printf("OK uart1 send %d\r\n", n);
        return;
    }
    if (strncmp(line, "uart1 read", 10) == 0 && (line[10] == '\0' || line[10] == ' ')) {
        if (!uart_ext_is_ready()) {
            console_out("ERR uart1 not ready\r\n");
            return;
        }
        long ms = 100;
        if (line[10] == ' ' && !console_parse_int(line + 11, 1L, 1000L, &ms)) {
            console_out("ERR uart1 read [ms]\r\n");
            return;
        }
        uint8_t buf[64];
        int n = uart_ext_read(buf, sizeof(buf), (uint32_t)ms);
        console_printf("UART1_READ n=%d hex=", n);
        for (int i = 0; i < n && i < 32; ++i) {
            console_printf("%02X", buf[i]);
        }
        console_out("\r\n");
        return;
    }
    if (strncmp(line, "uart1 test ", 11) == 0) {
        if (!uart_ext_is_ready()) {
            console_out("ERR uart1 not ready\r\n");
            return;
        }
        const char *text = line + 11;
        size_t len = strlen(text);
        if (len == 0U || len > 48U) {
            console_out("ERR uart1 test <1-48 chars>\r\n");
            return;
        }
        uart_ext_flush_input();
        int w = uart_ext_write(text, len);
        uint8_t buf[64];
        int got = 0;
        for (int i = 0; i < 4 && (size_t)got < len; ++i) {
            int n = uart_ext_read(buf + got, len - (size_t)got, 50U);
            if (n > 0) got += n;
        }
        bool match = (w == (int)len && got == (int)len &&
                      memcmp(buf, text, len) == 0);
        console_printf("%s uart1 test tx=%d rx=%d\r\n",
                       match ? "OK" : "ERR", w, got);
        return;
    }
    console_out("ERR uart1 [init|send|read|test]\r\n");
}

static void media_enc_cmd(const char *line)
{
    if (strcmp(line, "enc") == 0) {
        int delta = 0;
        (void)rotary_encoder_poll(&delta);
        console_printf("ENC ready=%u delta=%d pressed=%u\r\n",
                       rotary_encoder_is_ready() ? 1U : 0U, delta,
                       rotary_encoder_pressed() ? 1U : 0U);
        return;
    }
    if (strcmp(line, "enc reset") == 0) {
        rotary_encoder_reset();
        console_out("OK enc reset\r\n");
        return;
    }
    console_out("ERR enc [reset]\r\n");
}

static void media_player_cmd(const char *line)
{
    if (strcmp(line, "player") == 0 || strcmp(line, "player stat") == 0 ||
        strcmp(line, "aac") == 0 || strcmp(line, "aac stat") == 0) {
        media_player_stats_t st;
        media_player_get_stats(&st);
        console_printf("PLAYER active=%u playing=%u format=%s i2s=%u i2s_rate=%lu i2s_bits=%lu src_rate=%lu src_bits=%lu bytes=%lu frames=%lu frame=%lu errors=%lu resync=%lu i2s_err=%lu bt_frames=%lu\r\n",
                       st.active ? 1U : 0U, st.playing ? 1U : 0U,
                       media_format_name((media_fmt_t)st.format),
                       st.i2s_running ? 1U : 0U,
                       (unsigned long)st.i2s_rate,
                       (unsigned long)st.i2s_bits,
                       (unsigned long)st.sample_rate,
                       (unsigned long)st.source_bits,
                       (unsigned long)st.file_bytes,
                       (unsigned long)st.decoded_frames,
                       (unsigned long)st.frame_samples,
                       (unsigned long)st.errors,
                       (unsigned long)st.resyncs,
                       (unsigned long)st.i2s_write_fails,
                       (unsigned long)st.bt_frames);
        return;
    }
    if (strcmp(line, "stop") == 0 || strcmp(line, "aac stop") == 0) {
        if (media_player_request_stop()) {
            console_out("OK player stop\r\n");
        } else {
            console_out("OK player idle\r\n");
        }
        return;
    }
    if (strncmp(line, "play ", 5) == 0 || strncmp(line, "aac play ", 9) == 0) {
        const char *arg = (line[0] == 'p') ? (line + 5) : (line + 9);
        while (*arg == ' ') {
            ++arg;
        }
        if (arg[0] == '\0') {
            console_out("ERR play <file>\r\n");
            return;
        }
        if (arg[0] != '/' && !sd_card_is_mounted()) {
            console_out("ERR sd not mounted\r\n");
            return;
        }
        char path[MEDIA_PATH_MAX];
        make_sd_path(arg, path, sizeof(path));
        if (media_player_request_play(path)) {
            console_printf("OK play %s\r\n", path);
        } else {
            console_out("ERR player busy or invalid path\r\n");
        }
        return;
    }
      console_out("ERR player [stat] | play <file> | stop\r\n");
}

static const char *route_source_name(audio_route_source_t source)
{
    switch (source) {
        case AUDIO_ROUTE_SOURCE_USB: return "usb";
        case AUDIO_ROUTE_SOURCE_SD:  return "sd";
        case AUDIO_ROUTE_SOURCE_I2S: return "i2s";
        default: return "unknown";
    }
}

static const char *route_sink_name(audio_route_sink_t sink)
{
    return (sink == AUDIO_ROUTE_SINK_WIRED) ? "wired" : "bt";
}

static void route_input_state(uint32_t *rate, uint8_t *bits, bool *active)
{
    uint32_t r = 0U;
    uint8_t b = 0U;
    bool a = false;
    switch (audio_route_source()) {
        case AUDIO_ROUTE_SOURCE_USB:
            usb_audio_get_format(&r, &b, NULL);
            a = usb_audio_is_streaming();
            break;
        case AUDIO_ROUTE_SOURCE_I2S:
            r = i2s_in_rate();
            b = i2s_in_bits();
            a = i2s_in_is_running() && audio_route_i2s_is_playing();
            break;
        case AUDIO_ROUTE_SOURCE_SD: {
            media_player_stats_t st;
            media_player_get_stats(&st);
            a = st.active && st.playing;
            r = a ? st.sample_rate : 0U;
            b = a ? (uint8_t)st.source_bits : 0U;
            break;
        }
        default:
            break;
    }
    if (rate != NULL) *rate = r;
    if (bits != NULL) *bits = b;
    if (active != NULL) *active = a;
}

static bool route_select_source(audio_route_source_t source)
{
    if (source == AUDIO_ROUTE_SOURCE_USB) {
        media_player_stop_wait();
        audio_route_i2s_set_playing(false);
        i2s_input_route_release();
        if (i2s_in_is_running()) {
            i2s_in_stop();
        }
        usb_wired_route_clear();
        if (i2s_out_is_running()) {
            i2s_out_stop();
        }
        audio_route_source_select(AUDIO_ROUTE_SOURCE_USB);
        if (audio_route_sink() == AUDIO_ROUTE_SINK_BT) {
            a2dp_source_push_pcm_reset();
            if (usb_audio_is_streaming()) {
                usbpods_source_stream_start();
            }
        }
        return true;
    }
    if (source == AUDIO_ROUTE_SOURCE_I2S) {
        media_player_stop_wait();
        usb_wired_route_clear();
        if (i2s_out_is_running()) {
            i2s_out_stop();
        }
        if (!i2s_in_is_running()) {
            uint32_t rate = i2s_in_rate();
            uint8_t bits = i2s_in_bits();
            if (rate == 0U) rate = 48000U;
            if (bits != 16U && bits != 24U) bits = 16U;
            if (!i2s_in_start(rate, bits, i2s_in_role())) {
                return false;
            }
        }
        audio_route_i2s_set_playing(true);
        audio_route_source_select(AUDIO_ROUTE_SOURCE_I2S);
        if (audio_route_sink() == AUDIO_ROUTE_SINK_BT) {
            a2dp_source_push_pcm_reset();
            usbpods_source_stream_start();
        }
        return true;
    }
    if (source == AUDIO_ROUTE_SOURCE_SD) {
        if (audio_route_source() != AUDIO_ROUTE_SOURCE_SD) {
            audio_route_i2s_set_playing(false);
            i2s_input_route_release();
            if (i2s_in_is_running()) {
                i2s_in_stop();
            }
            usb_wired_route_clear();
            if (i2s_out_is_running()) {
                i2s_out_stop();
            }
            audio_route_sd_set_playing(false);
            audio_route_source_select(AUDIO_ROUTE_SOURCE_SD);
            if (audio_route_sink() == AUDIO_ROUTE_SINK_BT) {
                a2dp_source_push_pcm_reset();
            }
        }
        return true;
    }
    return false;
}

static bool route_select_sink(audio_route_sink_t sink)
{
    if (sink == AUDIO_ROUTE_SINK_BT) {
        audio_route_sink_select(AUDIO_ROUTE_SINK_BT);
        i2s_input_route_release();
        usb_wired_route_clear();
        media_player_stats_t st;
        media_player_get_stats(&st);
        if (!(st.active && st.i2s_running) && i2s_out_is_running()) {
            i2s_out_stop();
        }
        a2dp_source_push_pcm_reset();
        if (audio_route_bt_input_active()) {
            usbpods_source_stream_start();
        }
        return true;
    }
    if (sink == AUDIO_ROUTE_SINK_WIRED) {
        audio_route_sink_select(AUDIO_ROUTE_SINK_WIRED);
        a2dp_source_push_pcm_reset();
        return true;
    }
    return false;
}

static void media_route_cmd(const char *line)
{
    if (strcmp(line, "route") == 0 || strcmp(line, "route stat") == 0) {
        const audio_route_source_t source = audio_route_source();
        const audio_route_sink_t sink = audio_route_sink();
        uint32_t in_rate = 0U;
        uint8_t in_bits = 0U;
        bool in_active = false;
        route_input_state(&in_rate, &in_bits, &in_active);

        uint32_t req_rate = 0U;
        uint8_t req_bits = 0U;
        audio_route_wired_format_get(&req_rate, &req_bits);
        uint32_t out_rate = 0U;
        uint8_t out_bits = 0U;
        bool out_active = false;
        const char *bt_policy = "na";
        const char *wired_policy = "na";

        if (sink == AUDIO_ROUTE_SINK_BT) {
            uint32_t bt_rate = 0U;
            uint8_t bt_bits = 0U;
            if (a2dp_source_get_pcm_format(&bt_rate, &bt_bits)) {
                out_rate = bt_rate;
                out_bits = bt_bits;
            }
            out_active = check_is_streaming() && audio_route_bt_input_active();
            if (in_rate > 0U && bt_rate > 0U) {
                bt_policy = audio_route_bt_rate_allowed(in_rate, bt_rate) ? "ok" : "reject";
            }
        } else {
            if (in_rate > 0U && req_rate != 0U &&
                !audio_route_resolve_wired_format(in_rate, in_bits, &out_rate, &out_bits)) {
                wired_policy = "reject";
                out_rate = 0U;
                out_bits = 0U;
            } else {
                uint32_t eff_rate = 0U;
                uint8_t eff_bits = 0U;
                if (in_rate > 0U &&
                    audio_route_resolve_wired_format(in_rate, in_bits, &eff_rate, &eff_bits)) {
                    wired_policy = "ok";
                    out_rate = eff_rate;
                    out_bits = eff_bits;
                } else {
                    out_rate = req_rate;
                    out_bits = req_bits;
                }
                if (i2s_out_is_running()) {
                    out_rate = i2s_out_rate();
                    out_bits = i2s_out_bits();
                }
            }
            out_active = i2s_out_is_running();
        }

        usb_wired_route_stats_t uw;
        usb_wired_route_get_stats(&uw);
        console_printf("ROUTE src=%s sink=%s in_rate=%lu in_bits=%u out_rate=%lu out_bits=%u active=%u out_active=%u wired_req_rate=%lu wired_req_bits=%u bt_policy=%s wired_policy=%s usb_out=%lu usb_drop=%lu usb_ur=%lu usb_err=%lu\r\n",
                       route_source_name(source), route_sink_name(sink),
                       (unsigned long)in_rate, (unsigned)in_bits,
                       (unsigned long)out_rate, (unsigned)out_bits,
                       in_active ? 1U : 0U, out_active ? 1U : 0U,
                       (unsigned long)req_rate, (unsigned)req_bits,
                       bt_policy, wired_policy,
                       (unsigned long)uw.out_frames, (unsigned long)uw.drop_frames,
                       (unsigned long)uw.underruns, (unsigned long)uw.errors);
        return;
    }
    if (strncmp(line, "route src ", 10) == 0) {
        const char *arg = line + 10;
        audio_route_source_t src;
        if (strcmp(arg, "usb") == 0) src = AUDIO_ROUTE_SOURCE_USB;
        else if (strcmp(arg, "i2s") == 0) src = AUDIO_ROUTE_SOURCE_I2S;
        else if (strcmp(arg, "sd") == 0) src = AUDIO_ROUTE_SOURCE_SD;
        else {
            console_out("ERR route src usb|i2s|sd\r\n");
            return;
        }
        if (route_select_source(src)) {
            console_printf("OK route src %s\r\n", arg);
        } else {
            console_printf("ERR route src %s\r\n", arg);
        }
        return;
    }
    if (strncmp(line, "route sink ", 11) == 0) {
        const char *arg = line + 11;
        audio_route_sink_t sink;
        if (strcmp(arg, "bt") == 0) sink = AUDIO_ROUTE_SINK_BT;
        else if (strcmp(arg, "wired") == 0) sink = AUDIO_ROUTE_SINK_WIRED;
        else {
            console_out("ERR route sink bt|wired\r\n");
            return;
        }
        if (route_select_sink(sink)) {
            console_printf("OK route sink %s\r\n", arg);
        } else {
            console_printf("ERR route sink %s\r\n", arg);
        }
        return;
    }
    if (strncmp(line, "route fmt ", 10) == 0) {
        char rate_s[24] = {0};
        char bits_s[24] = {0};
        if (sscanf(line + 10, "%23s %23s", rate_s, bits_s) != 2) {
            console_out("ERR route fmt <auto|rate> <auto|16|24>\r\n");
            return;
        }
        uint32_t rate = 0U;
        if (strcmp(rate_s, "auto") != 0 && strcmp(rate_s, "0") != 0) {
            if (!parse_u32_arg(rate_s, &rate) || !audio_route_rate_supported(rate)) {
                console_out("ERR route fmt rate\r\n");
                return;
            }
        }
        uint8_t bits = 0U;
        if (strcmp(bits_s, "auto") != 0 && strcmp(bits_s, "0") != 0) {
            if (!parse_bits_arg(bits_s, &bits)) {
                console_out("ERR route fmt bits\r\n");
                return;
            }
        }
        if (!audio_route_wired_format_set(rate, bits)) {
            console_out("ERR route fmt\r\n");
            return;
        }
        console_printf("OK route fmt %lu %u\r\n", (unsigned long)rate, (unsigned)bits);
        return;
    }
    console_out("ERR route [stat|src usb|i2s|sd|sink bt|wired|fmt <auto|rate> <auto|16|24>]\r\n");
}

bool console_cmd_media(const char *line)
{
    if (strcmp(line, "media") == 0 || strcmp(line, "mediastat") == 0) {
        console_printf("MEDIA sd=%u i2s_in=%u i2s_out=%u uart1=%u enc=%u\r\n",
                       sd_card_is_mounted() ? 1U : 0U,
                       i2s_in_is_running() ? 1U : 0U,
                       i2s_out_is_running() ? 1U : 0U,
                       uart_ext_is_ready() ? 1U : 0U,
                       rotary_encoder_is_ready() ? 1U : 0U);
        return true;
    }
    if (strcmp(line, "route") == 0 || strncmp(line, "route ", 6) == 0) {
        media_route_cmd(line);
        return true;
    }
    if (strcmp(line, "player") == 0 || strncmp(line, "player ", 7) == 0 ||
        strcmp(line, "play") == 0 || strncmp(line, "play ", 5) == 0 ||
        strcmp(line, "stop") == 0 ||
        strcmp(line, "aac") == 0 || strncmp(line, "aac ", 4) == 0) {
        media_player_cmd(line);
        return true;
    }
    if (strcmp(line, "sd") == 0 || strncmp(line, "sd ", 3) == 0) {
        media_sd_cmd(line);
        return true;
    }
    if (strcmp(line, "i2s") == 0 || strncmp(line, "i2s ", 4) == 0) {
        media_i2s_cmd(line);
        return true;
    }
    if (strcmp(line, "uart1") == 0 || strncmp(line, "uart1 ", 6) == 0) {
        media_uart_cmd(line);
        return true;
    }
    if (strcmp(line, "enc") == 0 || strncmp(line, "enc ", 4) == 0) {
        media_enc_cmd(line);
        return true;
    }
    return false;
}
