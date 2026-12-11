/**
 * @file ingress.c
 * @brief Ingress 统一入口实现：把通道数据写入 xQueue_RawData。
 */
#include "comm/ingress.h"
#include "core/app_ipc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

static const char *TAG = "ingress";

esp_err_t ingress_push(ingress_source_t source, const SensorData_t *snap)
{
    (void)source;
    if (snap == NULL || xQueue_RawData == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (xQueueSend(xQueue_RawData, snap, 0) != pdTRUE) {
        ESP_LOGW(TAG, "raw queue full, frame dropped (seq=%u)", (unsigned)snap->seq);
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
