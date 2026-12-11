/**
 * @file app_ipc.c
 * @brief 创建与集中管理全局队列/事件组。
 */
#include "core/app_ipc.h"
#include "config/app_config.h"

#include "esp_log.h"

static const char *TAG = "app_ipc";

QueueHandle_t      xQueue_RawData = NULL;
QueueHandle_t      xQueue_MqttTx  = NULL;
EventGroupHandle_t xEventGroupNet = NULL;

esp_err_t app_ipc_init(void)
{
    ESP_LOGI(TAG, "app_ipc_init()");

    /* 数据队列：定长结构体，值拷贝传递，符合“禁动态分配”约束 */
    xQueue_RawData = xQueueCreate(QUEUE_RAW_CAP, sizeof(SensorData_t));
    if (xQueue_RawData == NULL) {
        ESP_LOGE(TAG, "create xQueue_RawData failed");
        return ESP_ERR_NO_MEM;
    }

    /* 上行队列：仅存 char* 指针，指向 cJSON 打包后短暂分配的 JSON 串 */
    xQueue_MqttTx = xQueueCreate(QUEUE_MQTT_CAP, sizeof(char *));
    if (xQueue_MqttTx == NULL) {
        ESP_LOGE(TAG, "create xQueue_MqttTx failed");
        return ESP_ERR_NO_MEM;
    }

    xEventGroupNet = xEventGroupCreate();
    if (xEventGroupNet == NULL) {
        ESP_LOGE(TAG, "create event group failed");
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "app_ipc_init done: queue(raw=%u, mqtt=%u), event_group created",
             QUEUE_RAW_CAP, QUEUE_MQTT_CAP);
    return ESP_OK;
}