/**
 * @file sd_card.c
 * @brief TF 卡挂载实现（SDMMC slot0 + 片上 LDO1 1.8 V）。
 */

#include "device/storage/sd_card.h"

#include <stdio.h>
#include <string.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"
#include "soc/soc_caps.h"

static const char *TAG = "sd_card";
static const char *kMountPoint = "/sdcard";

#define SD_LDO_CHANNEL_ID 1
#define SD_CLK_GPIO 24
#define SD_CMD_GPIO 25
#define SD_D0_GPIO  20
#define SD_D1_GPIO  21
#define SD_D2_GPIO  22
#define SD_D3_GPIO  23

static sd_pwr_ctrl_handle_t s_pwr_ctrl;
static sdmmc_card_t *s_card;
static bool s_mounted;
static char s_last_error[96] = "none";

static void set_error(const char *what, esp_err_t err)
{
    snprintf(s_last_error, sizeof(s_last_error), "%s: %s (%d)",
             what, esp_err_to_name(err), (int)err);
}

bool sd_card_init(void)
{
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
    if (s_mounted) {
        return true;
    }
    if (!sd_card_init()) {
        return false;
    }

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = 0; /* SDMMC slot0: fixed IO20-25 IOMUX on S31 */
    host.pwr_ctrl_handle = s_pwr_ctrl;
#if SOC_SDMMC_IO_UHS_POWER_EXTERNAL
    host.io_voltage = 1.8f;
#endif

    sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_cfg.width = 4;
    slot_cfg.cd = GPIO_NUM_NC;
    slot_cfg.wp = GPIO_NUM_NC;
#if SOC_SDMMC_USE_GPIO_MATRIX
    slot_cfg.clk = (gpio_num_t)SD_CLK_GPIO;
    slot_cfg.cmd = (gpio_num_t)SD_CMD_GPIO;
    slot_cfg.d0 = (gpio_num_t)SD_D0_GPIO;
    slot_cfg.d1 = (gpio_num_t)SD_D1_GPIO;
    slot_cfg.d2 = (gpio_num_t)SD_D2_GPIO;
    slot_cfg.d3 = (gpio_num_t)SD_D3_GPIO;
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
        return false;
    }
    s_mounted = true;
    set_error("ok", ESP_OK);
    ESP_LOGI(TAG, "mounted at %s", kMountPoint);
    sdmmc_card_print_info(stdout, s_card);
    return true;
}

void sd_card_unmount(void)
{
    if (!s_mounted || s_card == NULL) {
        s_mounted = false;
        s_card = NULL;
        return;
    }
    esp_err_t err = esp_vfs_fat_sdcard_unmount(kMountPoint, s_card);
    if (err != ESP_OK) {
        set_error("unmount", err);
        ESP_LOGW(TAG, "unmount failed: %s", esp_err_to_name(err));
    }
    s_card = NULL;
    s_mounted = false;
}

bool sd_card_is_mounted(void)
{
    return s_mounted;
}

const char *sd_card_mount_point(void)
{
    return kMountPoint;
}

const char *sd_card_last_error(void)
{
    return s_last_error;
}
