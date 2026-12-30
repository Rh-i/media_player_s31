/**
 * @file console_cmd_periph.c
 * @brief WT0132S31-S1 final main-board peripheral bring-up commands:
 *        UPIIC/RTCIIC bus scan/read/write.
 */

#include "console_internal.h"
#include "console.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "device/periph/i2c_buses.h"
#include "sdkconfig.h"

#ifndef CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ
#define CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ 100000
#endif

#define I2C_CMD_MAX_BYTES 32U

static const char *skip_spaces(const char *p)
{
    while (*p == ' ') {
        ++p;
    }
    return p;
}

static const char *parse_dec(const char *p, long min, long max, long *out)
{
    char *end = NULL;
    p = skip_spaces(p);
    if (*p == '\0') {
        return NULL;
    }
    long v = strtol(p, &end, 10);
    if (end == p || v < min || v > max) {
        return NULL;
    }
    if (*end != '\0' && *end != ' ') {
        return NULL;
    }
    *out = v;
    return end;
}

static const char *parse_hex(const char *p, unsigned long max, unsigned long *out)
{
    char *end = NULL;
    p = skip_spaces(p);
    if (*p == '\0') {
        return NULL;
    }
    unsigned long v = strtoul(p, &end, 16);
    if (end == p || v > max) {
        return NULL;
    }
    if (*end != '\0' && *end != ' ') {
        return NULL;
    }
    *out = v;
    return end;
}

static void i2c_print_devices(void)
{
    size_t count = 0U;
    const media_i2c_known_device_t *devs = media_i2c_known_devices(&count);
    for (size_t i = 0U; i < count; ++i) {
        console_printf("I2C_DEV bus=%d name=%s addr=0x%02X device=%s note=%s\r\n",
                       (int)devs[i].bus, media_i2c_bus_name(devs[i].bus),
                       (unsigned)devs[i].addr7, devs[i].name, devs[i].note);
    }
}

static void i2c_print_bus_line(media_i2c_bus_t bus)
{
    int scl = -1, sda = -1;
    media_i2c_bus_pins(bus, &scl, &sda);
    console_printf("I2C_BUS bus=%d name=%s scl=%d sda=%d ready=%u speed=%lu\r\n",
                   (int)bus, media_i2c_bus_name(bus), scl, sda,
                   media_i2c_bus_is_ready(bus) ? 1U : 0U,
                   (unsigned long)CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ);
}

static void i2c_scan_cmd(const char *rest)
{
    rest = skip_spaces(rest);
    int first_bus = 0;
    int last_bus = (int)MEDIA_I2C_BUS_COUNT - 1;
    uint32_t speed = 0U;

    if (*rest != '\0') {
        char bus_arg[16];
        const char *after = rest;
        size_t n = 0U;
        while (*after != '\0' && *after != ' ' && n + 1U < sizeof(bus_arg)) {
            bus_arg[n++] = *after++;
        }
        bus_arg[n] = '\0';
        if (strcmp(bus_arg, "all") != 0) {
            char *end = NULL;
            long b = strtol(bus_arg, &end, 10);
            if (end == bus_arg || *end != '\0' ||
                b < 0 || b >= (long)MEDIA_I2C_BUS_COUNT) {
                console_out("ERR i2c scan [0|1|all] [speed_hz]\r\n");
                return;
            }
            first_bus = last_bus = (int)b;
        }
        after = skip_spaces(after);
        if (*after != '\0') {
            char *end = NULL;
            unsigned long hz = strtoul(after, &end, 10);
            if (end == after || *end != '\0' || hz < 10000UL || hz > 400000UL) {
                console_out("ERR i2c scan speed 10000-400000\r\n");
                return;
            }
            speed = (uint32_t)hz;
        }
    }

    const uint32_t shown_speed = (speed == 0U)
        ? (uint32_t)CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ : speed;
    for (int b = first_bus; b <= last_bus; ++b) {
        int scl = -1, sda = -1;
        media_i2c_bus_pins((media_i2c_bus_t)b, &scl, &sda);
        uint8_t addrs[16];
        const int count = media_i2c_bus_scan((media_i2c_bus_t)b, speed,
                                             addrs, sizeof(addrs));
        if (count < 0) {
            console_printf("ERR i2c scan bus=%d name=%s scl=%d sda=%d\r\n",
                           b, media_i2c_bus_name((media_i2c_bus_t)b), scl, sda);
            continue;
        }
        console_printf("I2C_SCAN bus=%d name=%s scl=%d sda=%d speed=%lu count=%d addrs=",
                       b, media_i2c_bus_name((media_i2c_bus_t)b), scl, sda,
                       (unsigned long)shown_speed, count);
        size_t shown = (size_t)count;
        if (shown > sizeof(addrs)) {
            shown = sizeof(addrs);
        }
        for (size_t i = 0U; i < shown; ++i) {
            console_printf("0x%02X ", (unsigned)addrs[i]);
        }
        console_out("\r\n");
    }
}

static void i2c_get_cmd(const char *rest)
{
    long bus = -1;
    unsigned long addr = 0U, reg = 0U;
    const char *p = parse_dec(rest, 0L, (long)MEDIA_I2C_BUS_COUNT - 1L, &bus);
    if (p == NULL || (p = parse_hex(p, 0x7FUL, &addr)) == NULL ||
        (p = parse_hex(p, 0xFFUL, &reg)) == NULL) {
        console_out("ERR i2c get <bus> <addr_hex> <reg_hex> [len 1-32]\r\n");
        return;
    }
    long len = 1L;
    const char *tail = skip_spaces(p);
    if (*tail != '\0') {
        tail = parse_dec(tail, 1L, 32L, &len);
        if (tail == NULL || *skip_spaces(tail) != '\0') {
            console_out("ERR i2c get len 1-32\r\n");
            return;
        }
    }
    uint8_t data[I2C_CMD_MAX_BYTES];
    if (!media_i2c_bus_read_reg((media_i2c_bus_t)bus, (uint8_t)addr,
                                (uint8_t)reg, data, (size_t)len, 0U)) {
        console_printf("ERR i2c get bus=%ld addr=0x%02lX reg=0x%02lX\r\n",
                       bus, addr, reg);
        return;
    }
    console_printf("I2C_GET bus=%ld addr=0x%02lX reg=0x%02lX len=%ld data=",
                   bus, addr, reg, len);
    for (long i = 0L; i < len; ++i) {
        console_printf("%02X ", data[i]);
    }
    console_out("\r\n");
}

static void i2c_set_cmd(const char *rest)
{
    long bus = -1;
    unsigned long addr = 0U, reg = 0U;
    const char *p = parse_dec(rest, 0L, (long)MEDIA_I2C_BUS_COUNT - 1L, &bus);
    if (p == NULL || (p = parse_hex(p, 0x7FUL, &addr)) == NULL ||
        (p = parse_hex(p, 0xFFUL, &reg)) == NULL) {
        console_out("ERR i2c set <bus> <addr_hex> <reg_hex> <byte_hex>...\r\n");
        return;
    }
    uint8_t data[I2C_CMD_MAX_BYTES];
    size_t len = 0U;
    for (;;) {
        const char *tail = skip_spaces(p);
        if (*tail == '\0') {
            break;
        }
        if (len >= I2C_CMD_MAX_BYTES) {
            console_out("ERR i2c set too many bytes\r\n");
            return;
        }
        unsigned long byte = 0U;
        p = parse_hex(p, 0xFFUL, &byte);
        if (p == NULL) {
            console_out("ERR i2c set byte hex\r\n");
            return;
        }
        data[len++] = (uint8_t)byte;
    }
    if (len == 0U) {
        console_out("ERR i2c set needs data bytes\r\n");
        return;
    }
    if (!media_i2c_bus_write_reg((media_i2c_bus_t)bus, (uint8_t)addr,
                                 (uint8_t)reg, data, len, 0U)) {
        console_printf("ERR i2c set bus=%ld addr=0x%02lX reg=0x%02lX\r\n",
                       bus, addr, reg);
        return;
    }
    console_printf("OK i2c set bus=%ld addr=0x%02lX reg=0x%02lX len=%u\r\n",
                   bus, addr, reg, (unsigned)len);
}

bool console_cmd_periph(const char *line)
{
    if (strcmp(line, "i2c") == 0) {
        for (int b = 0; b < (int)MEDIA_I2C_BUS_COUNT; ++b) {
            i2c_print_bus_line((media_i2c_bus_t)b);
        }
        i2c_print_devices();
        console_out("usage: i2c dev | scan [0|1|all] [speed_hz] | "
                    "get <bus> <addr_hex> <reg_hex> [len] | "
                    "set <bus> <addr_hex> <reg_hex> <byte_hex>...\r\n");
        return true;
    }
    if (strncmp(line, "i2c ", 4) != 0) {
        return false;
    }
    const char *sub = skip_spaces(line + 4);
    if ((strncmp(sub, "dev", 3) == 0 &&
         (sub[3] == '\0' || sub[3] == ' '))) {
        i2c_print_devices();
        return true;
    }
    if (strncmp(sub, "scan", 4) == 0 &&
        (sub[4] == '\0' || sub[4] == ' ')) {
        i2c_scan_cmd(sub + 4);
        return true;
    }
    if (strncmp(sub, "get", 3) == 0 &&
        (sub[3] == '\0' || sub[3] == ' ')) {
        i2c_get_cmd(sub + 3);
        return true;
    }
    if (strncmp(sub, "set", 3) == 0 &&
        (sub[3] == '\0' || sub[3] == ' ')) {
        i2c_set_cmd(sub + 3);
        return true;
    }
    console_out("ERR i2c [dev|scan|get|set]\r\n");
    return true;
}
