/**
 * @file sd_card.c
 * @brief microSD 挂载实现（WT0132S31-S1 SDMMC slot0 + 片上 LDO1 1.8 V）+ 原始扇区读写（USB MSC）
 */

#include "device/storage/sd_card.h"

#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "bsp/board_pins.h"

#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"
#include "soc/soc_caps.h"

static const char *TAG = "sd_card";
static const char *kMountPoint = "/sdcard";

#define SD_LDO_CHANNEL_ID 1
#define SD_SECTOR_SIZE 512U

static sd_pwr_ctrl_handle_t s_pwr_ctrl;
static sdmmc_card_t *s_card;
/* 无锁快照供 USB 回调使用：TinyUSB 回调不能阻塞在 SD 互斥锁上。 */
static _Atomic bool s_mounted;
static _Atomic uint32_t s_sector_count;
static char s_last_error[96] = "none";
static SemaphoreHandle_t s_lock;

static void ensure_lock(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
}

void sd_card_lock(void)
{
    ensure_lock();
    if (s_lock != NULL) {
        (void)xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

void sd_card_unlock(void)
{
    if (s_lock != NULL) {
        (void)xSemaphoreGive(s_lock);
    }
}

static void set_error(const char *what, esp_err_t err)
{
    snprintf(s_last_error, sizeof(s_last_error), "%s: %s (%d)",
             what, esp_err_to_name(err), (int)err);
}

bool sd_card_init(void)
{
    ensure_lock();
    if (s_lock == NULL) {
        set_error("mutex", ESP_ERR_NO_MEM);
        ESP_LOGE(TAG, "SD mutex allocation failed");
        return false;
    }
    if (s_pwr_ctrl != NULL) {
        return true;
    }
    sd_pwr_ctrl_ldo_config_t ldo_cfg = {
        .ldo_chan_id = SD_LDO_CHANNEL_ID,
    };
    esp_err_t err = sd_pwr_ctrl_new_on_chip_ldo(&ldo_cfg, &s_pwr_ctrl);
    if (err != ESP_OK) {
        s_pwr_ctrl = NULL;
        set_error("ldo", err);
        ESP_LOGE(TAG, "on-chip LDO%d init failed: %s", SD_LDO_CHANNEL_ID, esp_err_to_name(err));
        return false;
    }
    ESP_LOGI(TAG, "on-chip LDO%d ready for SD pad (1.8 V)", SD_LDO_CHANNEL_ID);
    return true;
}

bool sd_card_mount(void)
{
    if (atomic_load_explicit(&s_mounted, memory_order_acquire)) {
        return true;
    }
    if (!sd_card_init()) {
        return false;
    }

    sd_card_lock();
    if (atomic_load_explicit(&s_mounted, memory_order_acquire)) {
        sd_card_unlock();
        return true;
    }

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = 0; /* SDMMC slot0: fixed IO20-25 IOMUX on S31 */
    host.pwr_ctrl_handle = s_pwr_ctrl;
    /* SD 默认 20 MHz 只有 ~3.6 MB/s 读；先尝试 High Speed 40 MHz，
       卡不支持时 sdmmc 驱动会自动回退到 20 MHz。 */
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
#if SOC_SDMMC_IO_UHS_POWER_EXTERNAL
    host.io_voltage = 1.8f;
#endif

    sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_cfg.width = 4;
#if BOARD_SD_CD_GPIO >= 0
    /* Final board wires SD_CD to GPIO1 (active low when card inserted);
       enable the weak internal pull-up because the socket is an open switch. */
    const gpio_config_t cd_cfg = {
        .pin_bit_mask = (1ULL << BOARD_SD_CD_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    (void)gpio_config(&cd_cfg);
    slot_cfg.cd = (gpio_num_t)BOARD_SD_CD_GPIO;
#else
    slot_cfg.cd = GPIO_NUM_NC;
#endif
    slot_cfg.wp = GPIO_NUM_NC; /* final board has no WP pin */
#if SOC_SDMMC_USE_GPIO_MATRIX
    slot_cfg.clk = (gpio_num_t)BOARD_SD_CLK_GPIO;
    slot_cfg.cmd = (gpio_num_t)BOARD_SD_CMD_GPIO;
    slot_cfg.d0 = (gpio_num_t)BOARD_SD_D0_GPIO;
    slot_cfg.d1 = (gpio_num_t)BOARD_SD_D1_GPIO;
    slot_cfg.d2 = (gpio_num_t)BOARD_SD_D2_GPIO;
    slot_cfg.d3 = (gpio_num_t)BOARD_SD_D3_GPIO;
#endif

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
    };

    esp_err_t err = esp_vfs_fat_sdmmc_mount(kMountPoint, &host, &slot_cfg, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        s_card = NULL;
        set_error("mount", err);
        ESP_LOGE(TAG, "mount failed: %s", esp_err_to_name(err));
        sd_card_unlock();
        return false;
    }
    if (s_card == NULL || s_card->csd.sector_size != SD_SECTOR_SIZE ||
        s_card->csd.capacity <= 0) {
        set_error("mount", ESP_ERR_INVALID_SIZE);
        ESP_LOGE(TAG, "unsupported SD sector size/capacity");
        (void)esp_vfs_fat_sdcard_unmount(kMountPoint, s_card);
        s_card = NULL;
        sd_card_unlock();
        return false;
    }

    const uint32_t capacity = (uint32_t)s_card->csd.capacity;
    atomic_store_explicit(&s_sector_count, capacity, memory_order_release);
    atomic_store_explicit(&s_mounted, true, memory_order_release);
    set_error("ok", ESP_OK);
    ESP_LOGI(TAG, "mounted at %s", kMountPoint);
    sdmmc_card_print_info(stdout, s_card);
    sd_card_unlock();
    return true;
}

void sd_card_unmount(void)
{
    sd_card_lock();
    atomic_store_explicit(&s_mounted, false, memory_order_release);
    atomic_store_explicit(&s_sector_count, 0U, memory_order_release);
    if (s_card == NULL) {
        sd_card_unlock();
        return;
    }
    esp_err_t err = esp_vfs_fat_sdcard_unmount(kMountPoint, s_card);
    if (err != ESP_OK) {
        set_error("unmount", err);
        ESP_LOGW(TAG, "unmount failed: %s", esp_err_to_name(err));
    }
    s_card = NULL;
    sd_card_unlock();
}

bool sd_card_is_mounted(void)
{
    return atomic_load_explicit(&s_mounted, memory_order_acquire);
}

const char *sd_card_mount_point(void)
{
    return kMountPoint;
}

const char *sd_card_last_error(void)
{
    return s_last_error;
}

bool sd_card_get_capacity(uint32_t *sector_count, uint32_t *sector_size)
{
    if (sector_count == NULL || sector_size == NULL) {
        return false;
    }
    /* 无锁读取挂载时发布的快照，避免 USB 回调阻塞在 SD/VFS 锁上。 */
    const uint32_t count = atomic_load_explicit(&s_sector_count, memory_order_acquire);
    if (!atomic_load_explicit(&s_mounted, memory_order_acquire) || count == 0U) {
        return false;
    }
    *sector_size = SD_SECTOR_SIZE;
    *sector_count = count;
    return true;
}

int32_t sd_card_read_raw(uint64_t byte_addr, void *buffer, uint32_t len)
{
    if (buffer == NULL) {
        return -1;
    }
    if (len == 0U) {
        return 0;
    }

    sd_card_lock();
    int32_t result = -1;
    if (!atomic_load_explicit(&s_mounted, memory_order_acquire) || s_card == NULL ||
        s_card->csd.sector_size != SD_SECTOR_SIZE || s_card->csd.capacity <= 0) {
        sd_card_unlock();
        return -1;
    }
    const uint64_t capacity_bytes = (uint64_t)s_card->csd.capacity * SD_SECTOR_SIZE;
    if (byte_addr > capacity_bytes || (uint64_t)len > capacity_bytes - byte_addr) {
        sd_card_unlock();
        return -1;
    }

    if ((byte_addr % SD_SECTOR_SIZE) == 0U && (len % SD_SECTOR_SIZE) == 0U) {
        const esp_err_t err = sdmmc_read_sectors(
            s_card, buffer, (size_t)(byte_addr / SD_SECTOR_SIZE), (size_t)(len / SD_SECTOR_SIZE));
        result = (err == ESP_OK) ? (int32_t)len : -1;
    } else {
        uint8_t tmp[SD_SECTOR_SIZE];
        uint8_t *dst = (uint8_t *)buffer;
        uint64_t addr = byte_addr;
        uint32_t done = 0U;
        result = (int32_t)len;
        while (done < len) {
            const uint32_t sector = (uint32_t)(addr / SD_SECTOR_SIZE);
            const uint32_t off = (uint32_t)(addr % SD_SECTOR_SIZE);
            uint32_t chunk = len - done;
            if (chunk > SD_SECTOR_SIZE - off) {
                chunk = SD_SECTOR_SIZE - off;
            }
            const esp_err_t err = sdmmc_read_sectors(s_card, tmp, sector, 1);
            if (err != ESP_OK) {
                result = -1;
                break;
            }
            memcpy(dst + done, tmp + off, chunk);
            addr += chunk;
            done += chunk;
        }
    }
    sd_card_unlock();
    return result;
}

int32_t sd_card_write_raw(uint64_t byte_addr, const void *buffer, uint32_t len)
{
    if (buffer == NULL) {
        return -1;
    }
    if (len == 0U) {
        return 0;
    }

    sd_card_lock();
    int32_t result = -1;
    if (!atomic_load_explicit(&s_mounted, memory_order_acquire) || s_card == NULL ||
        s_card->csd.sector_size != SD_SECTOR_SIZE || s_card->csd.capacity <= 0) {
        sd_card_unlock();
        return -1;
    }
    const uint64_t capacity_bytes = (uint64_t)s_card->csd.capacity * SD_SECTOR_SIZE;
    if (byte_addr > capacity_bytes || (uint64_t)len > capacity_bytes - byte_addr) {
        sd_card_unlock();
        return -1;
    }

    if ((byte_addr % SD_SECTOR_SIZE) == 0U && (len % SD_SECTOR_SIZE) == 0U) {
        const esp_err_t err = sdmmc_write_sectors(
            s_card, buffer, (size_t)(byte_addr / SD_SECTOR_SIZE), (size_t)(len / SD_SECTOR_SIZE));
        result = (err == ESP_OK) ? (int32_t)len : -1;
    } else {
        uint8_t tmp[SD_SECTOR_SIZE];
        const uint8_t *src = (const uint8_t *)buffer;
        uint64_t addr = byte_addr;
        uint32_t done = 0U;
        result = (int32_t)len;
        while (done < len) {
            const uint32_t sector = (uint32_t)(addr / SD_SECTOR_SIZE);
            const uint32_t off = (uint32_t)(addr % SD_SECTOR_SIZE);
            uint32_t chunk = len - done;
            if (chunk > SD_SECTOR_SIZE - off) {
                chunk = SD_SECTOR_SIZE - off;
            }
            esp_err_t err = sdmmc_read_sectors(s_card, tmp, sector, 1);
            if (err == ESP_OK) {
                memcpy(tmp + off, src + done, chunk);
                err = sdmmc_write_sectors(s_card, tmp, sector, 1);
            }
            if (err != ESP_OK) {
                result = -1;
                break;
            }
            addr += chunk;
            done += chunk;
        }
    }
    sd_card_unlock();
    return result;
}
