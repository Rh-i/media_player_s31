/**
 * @file i2c_buses.h
 * @brief WT0132S31-S1 final main-board I2C bring-up / diagnostics.
 *
 * Two hardware I2C controllers on ESP32-S31 (pin map in bsp/board_pins.h):
 *   bus 0 (HP I2C0, UPIIC):  SCL=GPIO6,  SDA=GPIO7  — ES8389 + RDA5807M + touch
 *   bus 1 (HP I2C1, RTCIIC): SCL=GPIO48, SDA=GPIO47 — external RTC + QMI8658A
 *
 * RTCIIC has 4.7k pull-ups to 3.3V (R21/R30); UPIIC follows the schematic.
 * Expected 7-bit device addresses are defined in bsp/board_devices.h and
 * exposed via media_i2c_known_devices(). The final main board has no
 * TCA9555, MPU6050 or LP I2C bus.
 *
 * Buses are created lazily on first use so the normal USB/BT/SD firmware
 * still boots when no external modules are connected.
 */

#ifndef USBPODS_I2C_BUSES_H
#define USBPODS_I2C_BUSES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MEDIA_I2C_BUS_UPIIC = 0,
    MEDIA_I2C_BUS_RTCIIC = 1,
    MEDIA_I2C_BUS_COUNT
} media_i2c_bus_t;

typedef struct {
    media_i2c_bus_t bus;
    uint8_t addr7;
    const char *name;
    const char *note;
} media_i2c_known_device_t;

const char *media_i2c_bus_name(media_i2c_bus_t bus);
void media_i2c_bus_pins(media_i2c_bus_t bus, int *scl, int *sda);
bool media_i2c_bus_is_ready(media_i2c_bus_t bus);

/** Expected on-board I2C devices (7-bit addresses) from board_devices.h. */
const media_i2c_known_device_t *media_i2c_known_devices(size_t *count);

/** Initialize (lazily) a bus. speed_hz=0 uses CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ. */
bool media_i2c_bus_init(media_i2c_bus_t bus, uint32_t speed_hz);

/**
 * Probe 7-bit addresses 0x08..0x77.
 * Returns number of devices found (or total found if >max_addrs) or -1 on bus error.
 */
int media_i2c_bus_scan(media_i2c_bus_t bus, uint32_t speed_hz,
                       uint8_t *addrs, size_t max_addrs);

/** Read len (1..32) bytes starting at 8-bit register/command byte. */
bool media_i2c_bus_read_reg(media_i2c_bus_t bus, uint8_t addr7, uint8_t reg,
                            uint8_t *data, size_t len, uint32_t speed_hz);

/** Write len (0..32) bytes after an 8-bit register/command byte. */
bool media_i2c_bus_write_reg(media_i2c_bus_t bus, uint8_t addr7, uint8_t reg,
                             const uint8_t *data, size_t len, uint32_t speed_hz);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_I2C_BUSES_H */
