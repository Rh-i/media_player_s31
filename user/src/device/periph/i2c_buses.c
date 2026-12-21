/**
 * @file i2c_buses.c
 * @brief Three-bus I2C bring-up/diagnostic helpers (new IDF i2c_master API).
 */

#include "device/periph/i2c_buses.h"

#include <string.h>

#include "driver/i2c_master.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "soc/soc_caps.h"

static const char *TAG = "i2c_buses";

#ifndef CONFIG_MEDIA_I2C0_SCL_GPIO
#define CONFIG_MEDIA_I2C0_SCL_GPIO 16
#endif
#ifndef CONFIG_MEDIA_I2C0_SDA_GPIO
#define CONFIG_MEDIA_I2C0_SDA_GPIO 17
#endif
#ifndef CONFIG_MEDIA_I2C0_INT_GPIO
#define CONFIG_MEDIA_I2C0_INT_GPIO 18
#endif
#ifndef CONFIG_MEDIA_I2C1_SCL_GPIO
#define CONFIG_MEDIA_I2C1_SCL_GPIO 47
#endif
#ifndef CONFIG_MEDIA_I2C1_SDA_GPIO
#define CONFIG_MEDIA_I2C1_SDA_GPIO 46
#endif
#ifndef CONFIG_MEDIA_I2C1_INT_GPIO
#define CONFIG_MEDIA_I2C1_INT_GPIO 48
#endif
#ifndef CONFIG_MEDIA_I2C_LP_SCL_GPIO
#define CONFIG_MEDIA_I2C_LP_SCL_GPIO 2
#endif
#ifndef CONFIG_MEDIA_I2C_LP_SDA_GPIO
#define CONFIG_MEDIA_I2C_LP_SDA_GPIO 3
#endif
#ifndef CONFIG_MEDIA_I2C_LP_INT_GPIO
#define CONFIG_MEDIA_I2C_LP_INT_GPIO 4
#endif
#ifndef CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ
#define CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ 100000
#endif

#define I2C_SCAN_FIRST 0x08U
#define I2C_SCAN_LAST  0x77U
#define I2C_MAX_TRANSFER 32U
#define I2C_TRANSFER_TIMEOUT_MS 100

static i2c_master_bus_handle_t s_bus[MEDIA_I2C_BUS_COUNT];
static uint32_t s_speed[MEDIA_I2C_BUS_COUNT];

static const char *const k_names[MEDIA_I2C_BUS_COUNT] = {
    "touch", "tca", "lp"
};

static const int k_scl[MEDIA_I2C_BUS_COUNT] = {
    CONFIG_MEDIA_I2C0_SCL_GPIO,
    CONFIG_MEDIA_I2C1_SCL_GPIO,
    CONFIG_MEDIA_I2C_LP_SCL_GPIO,
};

static const int k_sda[MEDIA_I2C_BUS_COUNT] = {
    CONFIG_MEDIA_I2C0_SDA_GPIO,
    CONFIG_MEDIA_I2C1_SDA_GPIO,
    CONFIG_MEDIA_I2C_LP_SDA_GPIO,
};

static const int k_int[MEDIA_I2C_BUS_COUNT] = {
    CONFIG_MEDIA_I2C0_INT_GPIO,
    CONFIG_MEDIA_I2C1_INT_GPIO,
    CONFIG_MEDIA_I2C_LP_INT_GPIO,
};

static bool valid_bus(media_i2c_bus_t bus)
{
    return (int)bus >= 0 && (int)bus < MEDIA_I2C_BUS_COUNT;
}

static uint32_t normalize_speed(uint32_t speed_hz)
{
    if (speed_hz == 0U) {
        speed_hz = (uint32_t)CONFIG_MEDIA_I2C_DEFAULT_SPEED_HZ;
    }
    if (speed_hz < 10000U) {
        speed_hz = 10000U;
    } else if (speed_hz > 400000U) {
        speed_hz = 400000U;
    }
    return speed_hz;
}

const char *media_i2c_bus_name(media_i2c_bus_t bus)
{
    return valid_bus(bus) ? k_names[bus] : "invalid";
}

void media_i2c_bus_pins(media_i2c_bus_t bus, int *scl, int *sda, int *int_gpio)
{
    if (!valid_bus(bus)) {
        if (scl != NULL) *scl = -1;
        if (sda != NULL) *sda = -1;
        if (int_gpio != NULL) *int_gpio = -1;
        return;
    }
    if (scl != NULL) *scl = k_scl[bus];
    if (sda != NULL) *sda = k_sda[bus];
    if (int_gpio != NULL) *int_gpio = k_int[bus];
}

bool media_i2c_bus_is_ready(media_i2c_bus_t bus)
{
    return valid_bus(bus) && s_bus[bus] != NULL;
}

static bool create_bus(media_i2c_bus_t bus, uint32_t speed_hz)
{
    if (!valid_bus(bus)) {
        return false;
    }
    if (s_bus[bus] != NULL) {
        return true;
    }

    i2c_master_bus_config_t cfg = {0};
    cfg.sda_io_num = (gpio_num_t)k_sda[bus];
    cfg.scl_io_num = (gpio_num_t)k_scl[bus];
    cfg.glitch_ignore_cnt = 7;
    /* Weak internal pullups help bench tests; external 4.7k is still required
       for 400 kHz / long Dupont wires. */
    cfg.flags.enable_internal_pullup = 1;

    if (bus == MEDIA_I2C_BUS_TOUCH) {
        cfg.i2c_port = I2C_NUM_0;
        cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    } else if (bus == MEDIA_I2C_BUS_TCA) {
        cfg.i2c_port = I2C_NUM_1;
        cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    } else {
#if SOC_LP_I2C_SUPPORTED
        cfg.i2c_port = LP_I2C_NUM_0;
        cfg.lp_source_clk = LP_I2C_SCLK_DEFAULT;
#else
        ESP_LOGE(TAG, "%s: LP I2C not supported on this target", k_names[bus]);
        return false;
#endif
    }

    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus[bus]);
    if (err != ESP_OK) {
        s_bus[bus] = NULL;
        ESP_LOGE(TAG, "bus %s init failed port=%d scl=%d sda=%d: %s",
                 k_names[bus], (int)cfg.i2c_port, k_scl[bus], k_sda[bus],
                 esp_err_to_name(err));
        return false;
    }
    s_speed[bus] = speed_hz;
    ESP_LOGI(TAG, "bus %s ready port=%d scl=%d sda=%d int=%d speed=%lu",
             k_names[bus], (int)cfg.i2c_port, k_scl[bus], k_sda[bus],
             k_int[bus], (unsigned long)speed_hz);
    return true;
}

bool media_i2c_bus_init(media_i2c_bus_t bus, uint32_t speed_hz)
{
    speed_hz = normalize_speed(speed_hz);
    return create_bus(bus, speed_hz);
}

int media_i2c_bus_scan(media_i2c_bus_t bus, uint32_t speed_hz,
                       uint8_t *addrs, size_t max_addrs)
{
    if (!valid_bus(bus) || !media_i2c_bus_init(bus, speed_hz)) {
        return -1;
    }
    if (addrs == NULL) {
        max_addrs = 0U;
    }
    int found = 0;
    for (uint16_t addr = I2C_SCAN_FIRST; addr <= I2C_SCAN_LAST; ++addr) {
        if (i2c_master_probe(s_bus[bus], addr, 20) == ESP_OK) {
            if ((size_t)found < max_addrs) {
                addrs[found] = (uint8_t)addr;
            }
            ++found;
        }
    }
    return found;
}

static bool add_device(media_i2c_bus_t bus, uint8_t addr7, uint32_t speed_hz,
                       i2c_master_dev_handle_t *out)
{
    i2c_device_config_t dev_cfg = {0};
    dev_cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    dev_cfg.device_address = addr7;
    dev_cfg.scl_speed_hz = speed_hz;
    esp_err_t err = i2c_master_bus_add_device(s_bus[bus], &dev_cfg, out);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "bus %s add dev 0x%02X failed: %s",
                 k_names[bus], (unsigned)addr7, esp_err_to_name(err));
        *out = NULL;
        return false;
    }
    return true;
}

bool media_i2c_bus_read_reg(media_i2c_bus_t bus, uint8_t addr7, uint8_t reg,
                            uint8_t *data, size_t len, uint32_t speed_hz)
{
    if (!valid_bus(bus) || data == NULL || len == 0U ||
        len > I2C_MAX_TRANSFER || addr7 > 0x7FU) {
        return false;
    }
    speed_hz = normalize_speed(speed_hz);
    if (!media_i2c_bus_init(bus, speed_hz)) {
        return false;
    }
    i2c_master_dev_handle_t dev = NULL;
    if (!add_device(bus, addr7, speed_hz, &dev)) {
        return false;
    }
    esp_err_t err = i2c_master_transmit_receive(dev, &reg, 1U, data, len,
                                                I2C_TRANSFER_TIMEOUT_MS);
    (void)i2c_master_bus_rm_device(dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "bus %s read 0x%02X reg 0x%02X failed: %s",
                 k_names[bus], (unsigned)addr7, (unsigned)reg,
                 esp_err_to_name(err));
        return false;
    }
    return true;
}

bool media_i2c_bus_write_reg(media_i2c_bus_t bus, uint8_t addr7, uint8_t reg,
                             const uint8_t *data, size_t len, uint32_t speed_hz)
{
    if (!valid_bus(bus) || len > I2C_MAX_TRANSFER || (len > 0U && data == NULL) ||
        addr7 > 0x7FU) {
        return false;
    }
    uint8_t buf[1U + I2C_MAX_TRANSFER];
    buf[0] = reg;
    if (len > 0U) {
        memcpy(&buf[1], data, len);
    }
    speed_hz = normalize_speed(speed_hz);
    if (!media_i2c_bus_init(bus, speed_hz)) {
        return false;
    }
    i2c_master_dev_handle_t dev = NULL;
    if (!add_device(bus, addr7, speed_hz, &dev)) {
        return false;
    }
    esp_err_t err = i2c_master_transmit(dev, buf, 1U + len,
                                        I2C_TRANSFER_TIMEOUT_MS);
    (void)i2c_master_bus_rm_device(dev);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "bus %s write 0x%02X reg 0x%02X failed: %s",
                 k_names[bus], (unsigned)addr7, (unsigned)reg,
                 esp_err_to_name(err));
        return false;
    }
    return true;
}
