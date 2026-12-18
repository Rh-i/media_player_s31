/**
 * @file sd_card.h
 * @brief WT9932S31-TINY 板载 TF 卡（SDMMC slot0，4-bit，FATFS）。
 *
 * 引脚固定：CLK=IO24, CMD=IO25, D0..D3=IO20..23；卡由板上 3.3 V 供电，
 * SD pad 由片上 LDO channel 1 供 1.8 V。本板没有 CD/WP 引脚。
 */

#ifndef USBPODS_SD_CARD_H
#define USBPODS_SD_CARD_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化片上 SD 电源控制（LDO1）。可重复调用。 */
bool sd_card_init(void);

/** 挂载 FATFS 到 /sdcard；失败返回 false，错误文本见 sd_card_last_error()。 */
bool sd_card_mount(void);

/** 卸载文件系统（保留 LDO 配置，可再次 mount）。 */
void sd_card_unmount(void);

bool sd_card_is_mounted(void);
const char *sd_card_mount_point(void);
const char *sd_card_last_error(void);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_SD_CARD_H */
