/**
 * @file data_process.c
 * @brief 核心业务：数据处理空壳实现（当前阶段仅登记）。
 */
#include "core/data_process.h"
#include "comm/sensor_data.h"
#include "core/app_ipc.h"
#include "config/app_config.h"
#include "drivers/monitor/wdt_guard.h"
#include "core/api/ui_api.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "stdio.h"
#include "stdlib.h"
#include "string.h"

static const char *TAG = "data_proc";

static SensorData_t  s_latest;
static bool          s_has_latest = false;
static SemaphoreHandle_t s_latest_lock = NULL;  /* 最新快照互斥锁 */

#if NET_ENABLE
/* 将一帧 SensorData_t 打包为堆上 cJSON 串（调用方负责 free()）。 */
static char *data_process_build_json(const SensorData_t *s)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) return NULL;

    char mac[18];
    snprintf(mac, sizeof(mac), "%02x:%02x:%02x:%02x:%02x:%02x",
             s->src_mac[0], s->src_mac[1], s->src_mac[2],
             s->src_mac[3], s->src_mac[4], s->src_mac[5]);
    cJSON_AddStringToObject(root, "src", mac);
    cJSON_AddNumberToObject(root, "node", s->node_id);
    cJSON_AddNumberToObject(root, "type", s->type);
    cJSON_AddNumberToObject(root, "seq", s->seq);
    cJSON_AddNumberToObject(root, "ts", (double)s->ts_ms);

    cJSON *arr = cJSON_AddArrayToObject(root, "v");
    for (size_t i = 0; i < s->n_values; i++) {
        cJSON_AddItemToArray(arr, cJSON_CreateNumber(s->values[i]));
    }

    char *json = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return json;
}
#endif

esp_err_t data_process_init(void)
{
    s_latest_lock = xSemaphoreCreateMutex();
    if (s_latest_lock == NULL) {
        ESP_LOGE(TAG, "create s_latest_lock failed");
        return ESP_ERR_NO_MEM;
    }

    /* TODO(T7): 用 ui_api_get_threshold() 做越限判断并 alert_raise()/clear() */
    return ESP_OK;
}

void data_process_task(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "data_process_task running on core %d", xPortGetCoreID());
    wdt_guard_register();

    SensorData_t snap;
    while (1) {
        wdt_guard_feed();
        /* 有界阻塞接收下行数据；当前仅打印验证 ingress->队列链路，
         * 阈值判断/JSON 打包/断网缓存等在 Step5 在此落地。
         * 超时(返回 pdFALSE)无明显数据，继续循环喂狗，保证 TWDT 正常。 */
        if (xQueueReceive(xQueue_RawData, &snap, pdMS_TO_TICKS(1000))) {
            /* 缓存最新快照，供邮件/日志等外部读取 */
            xSemaphoreTake(s_latest_lock, portMAX_DELAY);
            s_latest     = snap;
            s_has_latest = true;
            xSemaphoreGive(s_latest_lock);
            ui_api_notify(UI_EV_SENSOR);   /* 通知 UI：有新数据可刷 */

            if (snap.type == SENSOR_TYPE_ENV) {
                ESP_LOGI(TAG, "[ENV] node=%u seq=%u temp=%.2f C humi=%.2f %%RH lux=%.0f",
                         (unsigned)snap.node_id, (unsigned)snap.seq,
                         (double)snap.values[0], (double)snap.values[1],
                         (double)snap.values[2]);
            } else if (snap.type == SENSOR_TYPE_POWER) {
                ESP_LOGI(TAG, "[POWER] node=%u seq=%u pm25=%.0f ug/m3 charge=%.3f mAh current=%.1f mA",
                         (unsigned)snap.node_id, (unsigned)snap.seq,
                         (double)snap.values[0], (double)snap.values[1],
                         (double)snap.values[2]);
            } else {
                ESP_LOGI(TAG, "[type=%d] node=%u seq=%u v0=%.2f v1=%.2f v2=%.2f",
                         (int)snap.type, (unsigned)snap.node_id, (unsigned)snap.seq,
                         (double)snap.values[0], (double)snap.values[1],
                         (double)snap.values[2]);
            }

#if NET_ENABLE
            /* 在线时打包 JSON 上行；离线时直接丢弃（断网续传暂未实现） */
            if (xEventGroupGetBits(xEventGroupNet) & NET_BIT_MQTT_READY) {
                char *json = data_process_build_json(&snap);
                if (json) {
                    if (xQueueSend(xQueue_MqttTx, &json, 0) != pdTRUE) {
                        ESP_LOGW(TAG, "MQTT tx queue full, drop json");
                        free(json);   /* 队列拒收也要释放，防止堆积 */
                    }
                } else {
                    ESP_LOGE(TAG, "json build failed");
                }
            } else {
                ESP_LOGW(TAG, "MQTT offline, data skipped");
            }
#endif
        }
    }
}

esp_err_t data_process_get_latest(SensorData_t *out)
{
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    if (s_latest_lock == NULL) return ESP_ERR_INVALID_STATE;

    xSemaphoreTake(s_latest_lock, portMAX_DELAY);
    bool has = s_has_latest;
    if (has) *out = s_latest;
    xSemaphoreGive(s_latest_lock);

    return has ? ESP_OK : ESP_ERR_NOT_FOUND;
}