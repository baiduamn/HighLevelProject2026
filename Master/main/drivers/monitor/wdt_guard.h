/**
 * @file wdt_guard.h
 * @brief 关键任务看门狗统一封装（FreeRTOS Task WDT / esp_task_wdt）。
 *
 * 关键循环任务在任务首行调用 wdt_guard_register() 订阅自身到 TWDT，
 * 并在每个循环内周期调用 wdt_guard_feed() 喂狗。任一订阅任务卡死超过
 * CONFIG_ESP_TASK_WDT_TIMEOUT_S（默认 5s）未喂狗，将触发 TWDT panic，
 * 配合 CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH 抓取 CoreDump 后复位。
 *
 * 开关：APP_WDT_EN=1 生效；=0 时 register/feed 为空操作，便于排查对照。
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 订阅当前任务到 Task WDT。任务首行调用一次。 */
esp_err_t wdt_guard_register(void);

/** 喂当前任务的 Task WDT。每个循环内周期调用（间隔须 < TWDT 超时）。 */
void wdt_guard_feed(void);

#ifdef __cplusplus
}
#endif