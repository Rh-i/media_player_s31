/**
 * @file board_pins.h
 * @brief WT0132S31-S1 最终主控板引脚表（代码侧唯一引脚参考）。
 *
 * 唯一准绳：user/docs/pinout.xlsx（方案说明 / S31_62GPIO / 模组64P /
 * 接口_SH1.0-10P / 接口_QSPI_AMOLED / 接口_电源_按键_Strap）。
 *
 * 约定：
 * - 已有驱动的 GPIO 通过 main/Kconfig.projbuild 配置，默认值已同步最终板；
 *   本头文件提供 BOARD_* 别名和缺失配置的安全回退。
 * - 尚未接入驱动的最终板引脚（显示/触摸/电源/RTC/QMI8658A/WAKEPIN 等）也
 *   在此固定声明，后续驱动直接引用，避免再次散落魔数或误用 NC/strap。
 * - USB1 FS（FUSB Serial/JTAG，GPIO33/34）与 USB2 HS（HUSB，模组 pin33/34）
 *   为固定 PHY，不在普通 GPIO 分配表中驱动。
 * - 所有 GPIO 均不得使用保留/NC/strap：GPIO26–32/41 保留，GPIO35/38/39/40/
 *   46/58/59 NC，GPIO36/37/60/61 为 strap/BOOT，pin63 ANT 净空。
 */

#ifndef USBPODS_BOARD_PINS_H
#define USBPODS_BOARD_PINS_H

#include "sdkconfig.h"

/* ---- Kconfig 缺失时的最终板默认值（与 sdkconfig.defaults.esp32s31 一致） ---- */
#ifndef CONFIG_USBPODS_LED_GPIO
#define CONFIG_USBPODS_LED_GPIO 43
#endif
#ifndef CONFIG_USBPODS_LED_GPIO_ALT
#define CONFIG_USBPODS_LED_GPIO_ALT -1
#endif
#ifndef CONFIG_USBPODS_LED_COUNT
#define CONFIG_USBPODS_LED_COUNT 1
#endif

#ifndef CONFIG_MEDIA_I2S_IN_MCLK_GPIO
#define CONFIG_MEDIA_I2S_IN_MCLK_GPIO 52
#endif
#ifndef CONFIG_MEDIA_I2S_IN_BCLK_GPIO
#define CONFIG_MEDIA_I2S_IN_BCLK_GPIO 51
#endif
#ifndef CONFIG_MEDIA_I2S_IN_WS_GPIO
#define CONFIG_MEDIA_I2S_IN_WS_GPIO 50
#endif
#ifndef CONFIG_MEDIA_I2S_IN_DIN_GPIO
#define CONFIG_MEDIA_I2S_IN_DIN_GPIO 49
#endif

#ifndef CONFIG_MEDIA_I2S_OUT_MCLK_GPIO
#define CONFIG_MEDIA_I2S_OUT_MCLK_GPIO 15
#endif
#ifndef CONFIG_MEDIA_I2S_OUT_BCLK_GPIO
#define CONFIG_MEDIA_I2S_OUT_BCLK_GPIO 16
#endif
#ifndef CONFIG_MEDIA_I2S_OUT_WS_GPIO
#define CONFIG_MEDIA_I2S_OUT_WS_GPIO 17
#endif
#ifndef CONFIG_MEDIA_I2S_OUT_DOUT_GPIO
#define CONFIG_MEDIA_I2S_OUT_DOUT_GPIO 18
#endif

#ifndef CONFIG_MEDIA_UART_EXT_TX_GPIO
#define CONFIG_MEDIA_UART_EXT_TX_GPIO 53
#endif
#ifndef CONFIG_MEDIA_UART_EXT_RX_GPIO
#define CONFIG_MEDIA_UART_EXT_RX_GPIO 54
#endif

#ifndef CONFIG_MEDIA_ENC_A_GPIO
#define CONFIG_MEDIA_ENC_A_GPIO 57
#endif
#ifndef CONFIG_MEDIA_ENC_B_GPIO
#define CONFIG_MEDIA_ENC_B_GPIO 55
#endif
#ifndef CONFIG_MEDIA_ENC_S_GPIO
#define CONFIG_MEDIA_ENC_S_GPIO 56
#endif

#ifndef CONFIG_MEDIA_SD_CD_GPIO
#define CONFIG_MEDIA_SD_CD_GPIO 1
#endif

#ifndef CONFIG_MEDIA_I2C_UPIIC_SCL_GPIO
#define CONFIG_MEDIA_I2C_UPIIC_SCL_GPIO 6
#endif
#ifndef CONFIG_MEDIA_I2C_UPIIC_SDA_GPIO
#define CONFIG_MEDIA_I2C_UPIIC_SDA_GPIO 7
#endif
#ifndef CONFIG_MEDIA_I2C_RTCIIC_SCL_GPIO
#define CONFIG_MEDIA_I2C_RTCIIC_SCL_GPIO 48
#endif
#ifndef CONFIG_MEDIA_I2C_RTCIIC_SDA_GPIO
#define CONFIG_MEDIA_I2C_RTCIIC_SDA_GPIO 47
#endif

/* ---- 已实现外设：由 Kconfig 可覆盖，默认即最终主控板引脚 ---- */

/* 状态灯：LEDD / WS2812 数据，单颗 */
#define BOARD_LED_GPIO           CONFIG_USBPODS_LED_GPIO
#define BOARD_LED_GPIO_ALT       CONFIG_USBPODS_LED_GPIO_ALT
#define BOARD_LED_COUNT          CONFIG_USBPODS_LED_COUNT

/* 外部 I2S0 输入（SH1.0-10P，外部声音输入/UART 协商） */
#define BOARD_I2S0_MCLK_GPIO     CONFIG_MEDIA_I2S_IN_MCLK_GPIO
#define BOARD_I2S0_BCLK_GPIO     CONFIG_MEDIA_I2S_IN_BCLK_GPIO
#define BOARD_I2S0_WS_GPIO       CONFIG_MEDIA_I2S_IN_WS_GPIO
#define BOARD_I2S0_DIN_GPIO      CONFIG_MEDIA_I2S_IN_DIN_GPIO

/* I2S1（ES8389 + 模拟麦克风）：MCLK/BCLK/LRCK/DOUT/DIN = GPIO15–19 */
#define BOARD_I2S1_MCLK_GPIO     CONFIG_MEDIA_I2S_OUT_MCLK_GPIO
#define BOARD_I2S1_BCLK_GPIO     CONFIG_MEDIA_I2S_OUT_BCLK_GPIO
#define BOARD_I2S1_WS_GPIO       CONFIG_MEDIA_I2S_OUT_WS_GPIO
#define BOARD_I2S1_DOUT_GPIO     CONFIG_MEDIA_I2S_OUT_DOUT_GPIO
#define BOARD_I2S1_DIN_GPIO      19  /* ES8389 pin11 ASDOUT，预留给后续 I2S1 RX/模拟麦 */

/* UART1（SH1.0-10P） */
#define BOARD_UART1_TX_GPIO      CONFIG_MEDIA_UART_EXT_TX_GPIO
#define BOARD_UART1_RX_GPIO      CONFIG_MEDIA_UART_EXT_RX_GPIO

/* microSD（SDMMC slot0 固定 IOMUX；SD_CD=GPIO1，主动低有效） */
#define BOARD_SD_D0_GPIO         20
#define BOARD_SD_D1_GPIO         21
#define BOARD_SD_D2_GPIO         22
#define BOARD_SD_D3_GPIO         23
#define BOARD_SD_CLK_GPIO        24
#define BOARD_SD_CMD_GPIO        25
#define BOARD_SD_CD_GPIO         CONFIG_MEDIA_SD_CD_GPIO

/* I2C：UPIIC（ES8389 + RDA5807M + 触摸）与 RTCIIC（外部 RTC + QMI8658A） */
#define BOARD_UPIIC_SCL_GPIO     CONFIG_MEDIA_I2C_UPIIC_SCL_GPIO
#define BOARD_UPIIC_SDA_GPIO     CONFIG_MEDIA_I2C_UPIIC_SDA_GPIO
#define BOARD_RTCIIC_SCL_GPIO    CONFIG_MEDIA_I2C_RTCIIC_SCL_GPIO
#define BOARD_RTCIIC_SDA_GPIO    CONFIG_MEDIA_I2C_RTCIIC_SDA_GPIO

/* 拨轮编码器：A=57 / S=56 / B=55 */
#define BOARD_ENC_A_GPIO         CONFIG_MEDIA_ENC_A_GPIO
#define BOARD_ENC_B_GPIO         CONFIG_MEDIA_ENC_B_GPIO
#define BOARD_ENC_S_GPIO         CONFIG_MEDIA_ENC_S_GPIO

/* ---- 最终板已分配、驱动尚未实现的外设（固定 GPIO，勿复用） ---- */

#define BOARD_WAKEPIN_GPIO       0   /* 长按硬件开关机，短按唤醒/熄屏消息 */
#define BOARD_TOUCH_RST_GPIO     2   /* 触摸 RST，3.3k 下拉 */
#define BOARD_AMOLED_EN_GPIO     3   /* AMOLED/BV6820A ENA，100k 下拉 */
#define BOARD_LCD_TE_GPIO        4   /* RM690B0 TE 撕裂同步（可选） */
#define BOARD_TOUCH_INT_GPIO     5   /* 触摸 INT，10k 上拉 */

#define BOARD_LCD_RESX_GPIO      8   /* RM690B0 RESX → 面板 pin15 */
#define BOARD_LCD_D3_GPIO        9   /* QSPI DQ3 → 面板 pin24 (D1) */
#define BOARD_LCD_CSX_GPIO       10  /* QSPI CSX → 面板 pin21 */
#define BOARD_LCD_D0_GPIO        11  /* QSPI DQ0 → 面板 pin18 (SDI/RDX) */
#define BOARD_LCD_SCLK_GPIO      12  /* QSPI SCLK → 面板 pin20 */
#define BOARD_LCD_D1_GPIO        13  /* QSPI DQ1 → 面板 pin19 (DCX) */
#define BOARD_LCD_D2_GPIO        14  /* QSPI DQ2 → 面板 pin23 (D0) */

#define BOARD_BQ_BAT_ADC_GPIO    42  /* BQ24075RGTR 电池电压采样 */
#define BOARD_BQ_CHG_GPIO        44  /* BQ24075RGTR CHG 状态 */
#define BOARD_BQ_PGD_GPIO        45  /* BQ24075RGTR PGD 状态 */

/* USB1 FS（FUSB Serial/JTAG）为固定 GPIO；USB2 HS（HUSB）为模组专用 PHY */
#define BOARD_USB1_DM_GPIO       33
#define BOARD_USB1_DP_GPIO       34

/* Strap / 未用脚，仅供记录：不得作为普通 GPIO 使用 */
#define BOARD_STRAP_VDD_SPI_GPIO 36  /* 10k 上拉 3V3 */
#define BOARD_STRAP_JTAG_SEL_GPIO 37 /* 10k 上拉 3V3，选 USB Serial/JTAG */
#define BOARD_STRAP_R25_PULLUP_GPIO 60 /* R25 10k 上拉 3V3 */
#define BOARD_STRAP_BOOT_GPIO    61  /* BOOT，单独按钮/上拉 */

#endif /* USBPODS_BOARD_PINS_H */
