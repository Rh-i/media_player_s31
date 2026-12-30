/**
 * @file board_devices.h
 * @brief WT0132S31-S1 功能板 I2C 器件地址与屏幕控制器描述。
 *
 * 引脚/总线定义见 bsp/board_pins.h：
 *   UPIIC  (I2C0): SCL=GPIO6,  SDA=GPIO7  — ES8389 + RDA5807M + 触摸屏
 *   RTCIIC (I2C1): SCL=GPIO48, SDA=GPIO47 — 外部 RTC + QMI8658A（4.7k 上拉 3V3）
 *
 * 所有地址均为 I2C 7-bit 地址（8-bit 写地址 = addr7 << 1）。
 */

#ifndef USBPODS_BOARD_DEVICES_H
#define USBPODS_BOARD_DEVICES_H

/* ---- RTCIIC (GPIO48 SCL / GPIO47 SDA) ---- */
#define BOARD_RTC_I2C_ADDR7             0x51U
/* 原理图 ISA0=1，用户确认 7-bit 地址 0x6A；若 bring-up 无 ACK，先核对
   SA0/ISA0 电平与 QMI8658A 手册地址映射（0x6A/0x6B 的 SA0 对应关系）。 */
#define BOARD_QMI8658A_I2C_ADDR7        0x6AU
#define BOARD_QMI8658A_SA0_LEVEL        1U

/* ---- UPIIC (GPIO6 SCL / GPIO7 SDA) ---- */
/* ES8389: 7-bit 00100xy，xy = AD1+AD0；本板 AD1=1, AD0=1 -> 0010011b = 0x13 */
#define BOARD_ES8389_I2C_ADDR7          0x13U
#define BOARD_ES8389_AD1                1U
#define BOARD_ES8389_AD0                1U
/* RDA5807M: 7-bit 0010000b = 0x10 */
#define BOARD_RDA5807M_I2C_ADDR7        0x10U
/* 触摸屏: 7-bit 0x2C */
#define BOARD_TOUCH_I2C_ADDR7           0x2CU

/* ---- QSPI AMOLED（无 I2C 地址，独立 QSPI + 控制 GPIO） ---- */
#define BOARD_DISPLAY_CONTROLLER        "RM690B0"
#define BOARD_DISPLAY_BUS               "QSPI"
#define BOARD_DISPLAY_WIDTH             450U
#define BOARD_DISPLAY_HEIGHT            600U
#define BOARD_DISPLAY_COLOR_FORMAT      "RGB888"
#define BOARD_DISPLAY_QSPI_LANES        4U
#define BOARD_DISPLAY_BRIGHTNESS_CMD    0x51U
/* 屏幕引脚（RESX/CSX/SCLK/D0-D3/TE/AMOLED_EN/TOUCH_RST/TOUCH_INT）见 board_pins.h */

#endif /* USBPODS_BOARD_DEVICES_H */
