/**
 * @file alert.c
 * @brief 告警状态锁存最小实现：无任务、无 LED、无动态内存。
 *
 * TODO(T7): 在 data_process_task 里用 ui_api_get_threshold() 判断越限，
 *                  然后调用 alert_raise()；这里会自动通知 UI 刷新。
 */
#include "core/alert.h"
#include "core/api/ui_api.h"
#include "core/app_ipc.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <stdbool.h>

static const char *TAG = "alert";
static bool s_active = false;

esp_err_t alert_init(void)
{
    s_active = false;
    if (xEventGroupNet) {
        xEventGroupClearBits(xEventGroupNet, ALARM_BIT_ACTIVE);
    }
    return ESP_OK;
}

esp_err_t alert_raise(void)
{
    if (s_active) return ESP_OK;
    s_active = true;
    if (xEventGroupNet) xEventGroupSetBits(xEventGroupNet, ALARM_BIT_ACTIVE);
    ESP_LOGW(TAG, "alert raised (latched)");
    ui_api_notify(UI_EV_ALARM);
    return ESP_OK;
}

esp_err_t alert_clear(void)
{
    if (!s_active) return ESP_OK;
    s_active = false;
    if (xEventGroupNet) xEventGroupClearBits(xEventGroupNet, ALARM_BIT_ACTIVE);
    ESP_LOGI(TAG, "alert cleared");
    ui_api_notify(UI_EV_ALARM);
    return ESP_OK;
}

bool alert_is_active(void)
{
    return s_active;
}
