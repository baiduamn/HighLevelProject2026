/**
 * @file wdt_guard.c @brief 关键任务看门狗统一封装实现。
 */
#include "drivers/monitor/wdt_guard.h"
#include "config/app_config.h"

#include "esp_log.h"
#include "esp_task_wdt.h"

static const char *TAG = "wdt";

#if APP_WDT_EN

esp_err_t wdt_guard_register(void)
{
    /* NULL 表示订阅当前运行任务 */
    esp_err_t err = esp_task_wdt_add(NULL);
    if (err == ESP_OK) {
        ESP_LOGD(TAG, "task subscribed to TWDT (prio=%d)", (int)uxTaskPriorityGet(NULL));
    } else if (err == ESP_ERR_INVALID_STATE) {
        ESP_LOGD(TAG, "TWDT not enabled / already subscribed");
    } else {
        ESP_LOGW(TAG, "esp_task_wdt_add failed: %s", esp_err_to_name(err));
    }
    return err;
}

void wdt_guard_feed(void)
{
    esp_task_wdt_reset();   /* 喂当前任务 */
}

#else /* !APP_WDT_EN */

esp_err_t wdt_guard_register(void)
{
    return ESP_OK;   /* 关闭态：空操作 */
}

void wdt_guard_feed(void)
{
}

#endif /* APP_WDT_EN */