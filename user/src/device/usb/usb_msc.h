/**
 * @file usb_msc.h
 * @brief USB Mass Storage (MSC) — 将 microSD 卡暴露为 HUSB U 盘
 */

#ifndef __USBPODS_USB_MSC_H__
#define __USBPODS_USB_MSC_H__

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化 MSC 异步 I/O 队列与工作线程（app_init 调用一次）。 */
void usb_msc_init(void);

/** 请求工作线程异步尝试挂载 SD 卡（不阻塞调用者/USB 任务）。 */
void usb_msc_request_mount(void);

/** USB 主机完成配置：标记主机活跃并使旧异步请求失效，同时请求挂载 SD 卡。 */
void usb_msc_notify_usb_mounted(void);

/** USB 主机卸载/断开：使在途异步请求失效。 */
void usb_msc_notify_usb_umounted(void);

/** USB 主机当前是否已配置挂载（供设备侧写 FAT 前检查）。 */
bool usb_msc_host_active(void);

#ifdef __cplusplus
}
#endif

#endif /* __USBPODS_USB_MSC_H__ */
