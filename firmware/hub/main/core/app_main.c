/**
 * @file app_main.c
 * @brief 系统入口：初始化显示/网络/ESP-NOW，创建 mqtt / espnow / dproc 三个任务。
 *
 * 数据流：
 *   从机端 --ESP-NOW--> espnow_link_task --ingress--> xQueue_RawData
 *        --data_process_task--> xQueue_MqttTx --mqtt_comm_task--> broker
 *   旁支：ui_api 把上面所有状态聚合成一份快照，UI 定时读取显示。
 *
 * 传感器全部在从机，主机不初始化任何 I2C/UART 传感器。
 */
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "config/app_config.h"
#include "core/app_ipc.h"
#include "core/api/ui_api.h"
#include "core/alert.h"
#include "drivers/net/wifi_keepalive.h"
#include "drivers/net/mqtt_comm.h"
#include "drivers/net/smtp_client.h"
#include "core/data_process.h"
#include "drivers/display/display_lvgl.h"
#include "comm/espnow_link.h"

static const char *TAG = "app_main";

void app_main(void)
{
    ESP_LOGI(TAG, "== ESP32 gateway boot ==");

    /* 1. IPC 与接口层最先就绪（事件组/队列/回调表） */
    ESP_ERROR_CHECK(app_ipc_init());
    ESP_ERROR_CHECK(ui_api_init());
    ESP_ERROR_CHECK(alert_init());

    /* 2. ESP-NOW：Wi-Fi 驱动总会初始化（ESP-NOW 必需）；
     *    NET_ENABLE=0 时不连路由器、不启 MQTT。 */
#if NET_ENABLE
    ESP_ERROR_CHECK(wifi_keepalive_init());
#endif
    ESP_ERROR_CHECK(espnow_link_init());
#if NET_ENABLE
    ESP_ERROR_CHECK(mqtt_comm_init());
#endif
    /* SMTP 无需 init：凭据在 smtp_client.c 内惰性加载，由 ui_api_send_mail 触发 */

    /* 3. 业务 */
    ESP_ERROR_CHECK(data_process_init());

#if DISPLAY_ENABLE
    /* 4. 屏幕：失败不阻断无屏运行 */
    if (display_lvgl_init() != ESP_OK) {
        ESP_LOGE(TAG, "display init failed, continue headless");
    }
#endif

    /* 5. 任务：网络 / ESP-NOW 接收 / 数据处理（传感器全部在从机） */
#if NET_ENABLE
    xTaskCreatePinnedToCore(mqtt_comm_task,     "mqtt",   TASK_STACK_NET,   NULL,
                            TASK_PRIO_MQTT,  NULL, APP_CORE_NET);
#endif
    xTaskCreatePinnedToCore(espnow_link_task,   "espnow", TASK_STACK_RADIO, NULL,
                            TASK_PRIO_RADIO, NULL, APP_CORE_BUSINESS);
    xTaskCreatePinnedToCore(data_process_task,  "dproc",  TASK_STACK_DATA,  NULL,
                            TASK_PRIO_DATA,  NULL, APP_CORE_BUSINESS);

#if NET_ENABLE
    ESP_LOGI(TAG, "== tasks created: mqtt, espnow, dproc ==");
#else
    ESP_LOGI(TAG, "== tasks created: espnow, dproc (network disabled) ==");
#endif
    ESP_LOGI(TAG, "接口说明见 README.md，入口是 ui_api.h");
}
