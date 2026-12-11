/**
 * @file pinmap.h
 * @brief 硬件管脚映射集中管理：所有 GPIO 在此统一声明。
 *
 * 目标：方便跨 ESP32 芯片移植。换芯片时只需修改本文件（管脚号、
 * 兼用性/strapping 约束），业务代码一律使用 PIN_* / PIN_I2C*_* 宏，
 * 不改任何调用处。
 *
 * 命名约定：
 *   PIN_STATUS_* / PIN_ALERT_* : 直连外设（灯、告警输出）
 *   PIN_LCD_*                  : 显示屏 QSPI
 *   PIN_TOUCH_*                : 触摸 I2C_NUM_1 (SDA/SCL/RST/INT)
 *   PIN_I2C0_*                 : 下行传感器 I2C_NUM_0
 *   PIN_PM25_*                 : DC01 PM2.5 (UART1)
 *   PIN_LTC_*                  : LTC4150 库伦计 (INT/POL/CLR)
 *
 * 注意：0/3/45/46 是 ESP32-S3 strapping 引脚，默认不复用。
 */
#pragma once

#include "hal/gpio_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ================= 直连外设 ================= */
#define PIN_STATUS_LED   GPIO_NUM_48   /* WS2812 状态指示灯 (RGB, RMT) */
#define PIN_ALERT        GPIO_NUM_4    /* 继电器/蜂鸣器告警输出 (高电平有效) */

/* ================= 显示屏 (CO5300 QSPI) ================= */
#define PIN_LCD_CS          GPIO_NUM_9
#define PIN_LCD_SCK         GPIO_NUM_12
#define PIN_LCD_D0          GPIO_NUM_13   /* QSPI D0 */
#define PIN_LCD_D1          GPIO_NUM_14   /* QSPI D1 */
#define PIN_LCD_D2          GPIO_NUM_15   /* QSPI D2 */
#define PIN_LCD_D3          GPIO_NUM_16   /* QSPI D3 */
#define PIN_LCD_RST         GPIO_NUM_10
#define PIN_LCD_TE          GPIO_NUM_11   /* 未使用 */

/* ================= 触摸 (CST820, I2C_NUM_1) ================= */
/* 决策：与下行 I2C0 隔离，触摸单走一路到 I2C_NUM_1。 */
#define PIN_TOUCH_SDA       GPIO_NUM_39
#define PIN_TOUCH_SCL       GPIO_NUM_40
#define PIN_TOUCH_RST       GPIO_NUM_NC
#define PIN_TOUCH_INT       GPIO_NUM_NC

/* ================= 下行传感器总线 (I2C_NUM_0) ================= */
#define PIN_I2C0_SDA        GPIO_NUM_41 /* 需按实际接线调整 */
#define PIN_I2C0_SCL        GPIO_NUM_42

/* ================= DC01 红外 PM2.5 (UART1) ================= */
/* 仅接传感器 TX -> ESP32 RX；TX 预留备用。按实际接线调整。 */
#define PIN_PM25_UART_TX    GPIO_NUM_17
#define PIN_PM25_UART_RX    GPIO_NUM_18

/* ================= LTC4150 库伦计 ================= */
/* INT: 每个电荷单位输出低脉冲；POL: 低=放电，高=充电；CLR 可不接 */
#define PIN_LTC_INT         GPIO_NUM_6
#define PIN_LTC_POL         GPIO_NUM_7
#define PIN_LTC_CLR         GPIO_NUM_NC

/* ================= 用户按键 ================= */
#define PIN_KEY             GPIO_NUM_5  /* 用户按键（低电平有效，内部上拉） */

#ifdef __cplusplus
}
#endif