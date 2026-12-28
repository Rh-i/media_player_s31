/**
 * @file sd_card.h
 * @brief WT0132S31-S1 最终主控板 microSD（SDMMC slot0，4-bit，FATFS）。
 *
 * 引脚固定：D0..D3=GPIO20..23、CLK=GPIO24、CMD=GPIO25、SD_CD=GPIO1；
 * 卡由板上 3.3 V 供电，SD pad 由片上 LDO channel 1 供 1.8 V，无 WP 引脚。
 */

#ifndef USBPODS_SD_CARD_H
#define USBPODS_SD_CARD_H

#include <stdbool.h>
#include <stdint.h>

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

/** 获取已挂载卡容量（sector_count × 512 字节）；无锁快照，可在 USB 回调中调用。 */
bool sd_card_get_capacity(uint32_t *sector_count, uint32_t *sector_size);

/** 原始字节读写（USB MSC 使用）：按 512 字节扇区访问，返回字节数或 -1。 */
int32_t sd_card_read_raw(uint64_t byte_addr, void *buffer, uint32_t len);
int32_t sd_card_write_raw(uint64_t byte_addr, const void *buffer, uint32_t len);

/** 与 TF 卡/VFS 访问互斥的锁（供媒体读与 USB MSC 原始访问共用）。 */
void sd_card_lock(void);
void sd_card_unlock(void);

#ifdef __cplusplus
}
#endif

#endif /* USBPODS_SD_CARD_H */
