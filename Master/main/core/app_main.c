/**
 * @file app_main.c
 * @brief 系统入口（骨架）：初始化各模块，创建 6 个任务（传感器任务可选），仅做编排不做业务。
 *
 * 数据流：
 *   从机端 --ESP-NOW--> espnow_link_task --ingress--> xQueue_RawData
 *        --data_process_task--> xQueue_MqttTx --mqtt_comm_task--> broker
 *   旁支：ui_api 把上面所有状态聚合成一份快照，UI 定时读取显示。
 *
 * WiFi 是事件驱动自洽的，不需要单独任务；告警/按键/LED/CLI 等
 * 验证期模块已全部移除，详见 docs/DEVELOPMENT.md。
 * AHT20/VEML7700 共用下行 I2C0；DC01 走 UART1；LTC4150 走 GPIO 中断。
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
#include "drivers/sensor/i2c_sensor.h"
#include "drivers/sensor/dc01_pm25.h"
#include "drivers/sensor/ltc4150.h"
#include "comm/espnow_link.h"

static const char *TAG = "app_main";

void app_main(void)
{
    ESP_LOGI(TAG, "== ESP32 gateway boot ==");

    /* 1. IPC 与接口层最先就绪（事件组/队列/回调表） */
    ESP_ERROR_CHECK(app_ipc_init());
    ESP_ERROR_CHECK(ui_api_init());
    ESP_ERROR_CHECK(alert_init());

    /* 2. 网络：WiFi 驱动内含 nvs_flash_init，必须最先；ESP-NOW 依赖 STA 已启动 */
    ESP_ERROR_CHECK(wifi_keepalive_init());
    ESP_ERROR_CHECK(espnow_link_init());
    ESP_ERROR_CHECK(mqtt_comm_init());
    /* SMTP 无需 init：凭据在 smtp_client.c 内惰性加载，由 ui_api_send_mail 触发 */

    /* 3. 业务 */
    ESP_ERROR_CHECK(data_process_init());

#if DISPLAY_ENABLE
    /* 4. 屏幕：失败不阻断无屏运行 */
    if (display_lvgl_init() != ESP_OK) {
        ESP_LOGE(TAG, "display init failed, continue headless");
    }
#endif

    /* 5. 传感器：任一失败只跳过对应任务，不阻断网关主流程 */
    esp_err_t i2c_err = i2c_sensor_init();
    if (i2c_err != ESP_OK) {
        ESP_LOGE(TAG, "I2C sensors init failed (%s), skip task", esp_err_to_name(i2c_err));
    }
    esp_err_t dc01_err = dc01_pm25_init();
    if (dc01_err != ESP_OK) {
        ESP_LOGE(TAG, "DC01 PM2.5 init failed (%s), skip task", esp_err_to_name(dc01_err));
    }
    esp_err_t ltc_err = ltc4150_init();
    if (ltc_err != ESP_OK) {
        ESP_LOGE(TAG, "LTC4150 init failed (%s), skip task", esp_err_to_name(ltc_err));
    }

    /* 6. 任务：mqtt / espnow / dproc + 3 个传感器采集/上报任务 */
    xTaskCreatePinnedToCore(mqtt_comm_task,     "mqtt",   TASK_STACK_NET,   NULL,
                            TASK_PRIO_MQTT,  NULL, APP_CORE_NET);
    xTaskCreatePinnedToCore(espnow_link_task,   "espnow", TASK_STACK_RADIO, NULL,
                            TASK_PRIO_RADIO, NULL, APP_CORE_BUSINESS);
    xTaskCreatePinnedToCore(data_process_task,  "dproc",  TASK_STACK_DATA,  NULL,
                            TASK_PRIO_DATA,  NULL, APP_CORE_BUSINESS);
    if (i2c_err == ESP_OK) {
        xTaskCreatePinnedToCore(i2c_sensor_task, "i2cs", TASK_STACK_SENSOR, NULL,
                                TASK_PRIO_SENSOR, NULL, APP_CORE_BUSINESS);
    }
    if (dc01_err == ESP_OK) {
        xTaskCreatePinnedToCore(dc01_pm25_task, "pm25", TASK_STACK_PM25, NULL,
                                TASK_PRIO_PM25, NULL, APP_CORE_BUSINESS);
    }
    if (ltc_err == ESP_OK) {
        xTaskCreatePinnedToCore(ltc4150_task, "ltc", TASK_STACK_COULOMB, NULL,
                                TASK_PRIO_COULOMB, NULL, APP_CORE_BUSINESS);
    }

    ESP_LOGI(TAG, "== tasks created: mqtt, espnow, dproc%s%s%s ==",
             i2c_err == ESP_OK ? ", i2c_sensors" : "",
             dc01_err == ESP_OK ? ", pm25" : "",
             ltc_err == ESP_OK ? ", ltc" : "");
    ESP_LOGI(TAG, "接口说明见 docs/DEVELOPMENT.md，入口是 ui_api.h");
}
