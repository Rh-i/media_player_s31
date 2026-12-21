/**
 * @file i2c_buses.h
 * @brief Companion board Rev B I2C bus bring-up / diagnostics.
 *
 * Three independent hardware I2C controllers on ESP32-S31:
 *   bus 0 (HP I2C0):    GTW623 touch,       SCL=GPIO16, SDA=GPIO17, INT=GPIO18
 *   bus 1 (HP I2C1):    TCA9555,            SCL=GPIO47, SDA=GPIO46, INT=GPIO48
 *   bus 2 (LP_I2C0):    MPU6050 + CS43131,  SCL=GPIO2,  SDA=GPIO3,  INT=GPIO4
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
    MEDIA_I2C_BUS_TOUCH = 0,
    MEDIA_I2C_BUS_TCA = 1,
    MEDIA_I2C_BUS_LP = 2,
    MEDIA_I2C_BUS_COUNT
} media_i2c_bus_t;

const char *media_i2c_bus_name(media_i2c_bus_t bus);
void media_i2c_bus_pins(media_i2c_bus_t bus, int *scl, int *sda, int *int_gpio);
bool media_i2c_bus_is_ready(media_i2c_bus_t bus);

/** Initialize (lazily) a bus. speed_hz=0 uses CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ. */
bool media_i2c_bus_init(media_i2c_bus_t bus, uint32_t speed_hz);

/**
 * Probe 7-bit addresses 0x08..0x77.
 * Returns number of devices found (0..max_addrs) or -1 on bus error.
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
