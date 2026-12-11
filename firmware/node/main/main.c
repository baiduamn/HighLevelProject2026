/*
 * ESP-NOW node（ESP32-S3）—— 从机
 *
 * 按角色采集传感器，周期性通过 ESP-NOW 上报遥测；
 * 同时响应主机下发的 CMD（修改上报周期 / 重启）。
 */

#include <string.h>

#include "sdkconfig.h"

#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "espnow_link.h"
#include "espnow_protocol.h"
#include "sensors.h"
#include "status_led.h"

static const char *TAG = "node";

#if defined(CONFIG_NODE_ROLE_POWER)
#define NODE_ROLE_VALUE NODE_ROLE_POWER
#else
#define NODE_ROLE_VALUE NODE_ROLE_ENV
#endif

#ifdef CONFIG_NODE_LED_TYPE_WS2812
#define NODE_LED_TYPE STATUS_LED_WS2812
#else
#define NODE_LED_TYPE STATUS_LED_GPIO
#endif

#ifdef CONFIG_NODE_LED_ACTIVE_LOW
#define NODE_LED_ACTIVE_LOW true
#else
#define NODE_LED_ACTIVE_LOW false
#endif

static volatile uint32_t s_period_ms = CONFIG_NODE_REPORT_PERIOD_MS;
static volatile bool     s_reboot    = false;

static void on_rx(const espnow_frame_t *frame, const uint8_t src_mac[6])
{
    if (frame->type != ESPNOW_MSG_CMD || frame->len != sizeof(cmd_payload_t)) {
        return;
    }

    cmd_payload_t cmd;
    memcpy(&cmd, frame->payload, sizeof(cmd));

    switch (cmd.cmd) {
    case ESPNOW_CMD_SET_INTERVAL:
        if (cmd.arg >= 200 && cmd.arg <= 60000) {
            s_period_ms = (uint32_t)cmd.arg;
            espnow_link_send_ack(src_mac, cmd.cmd, 0);
        } else {
            espnow_link_send_ack(src_mac, cmd.cmd, -1);
        }
        break;

    case ESPNOW_CMD_REBOOT:
        espnow_link_send_ack(src_mac, cmd.cmd, 0);
        s_reboot = true;
        break;

    default:
        espnow_link_send_ack(src_mac, cmd.cmd, -1);
        break;
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "node starting: id=%d role=%d",
             CONFIG_NODE_DEVICE_ID, (int)NODE_ROLE_VALUE);

    ESP_ERROR_CHECK(espnow_link_init());
    ESP_ERROR_CHECK(espnow_link_set_rx_cb(on_rx));
    ESP_ERROR_CHECK(status_led_init(CONFIG_NODE_LED_GPIO, NODE_LED_TYPE,
                                    NODE_LED_ACTIVE_LOW, 0, 0, 32));
    ESP_ERROR_CHECK(sensors_init((sensor_role_t)NODE_ROLE_VALUE));

    uint16_t seq = 0;

    for (;;) {
        SensorData_t data;
        if (sensors_read((sensor_role_t)NODE_ROLE_VALUE, &data) == ESP_OK) {
            seq++;

            status_led_set(true);
            esp_err_t err = espnow_link_send_telemetry(CONFIG_NODE_DEVICE_ID,
                                                       NODE_ROLE_VALUE, seq, &data);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "telemetry send failed: %s", esp_err_to_name(err));
            }
            vTaskDelay(pdMS_TO_TICKS(20));
            status_led_set(false);
        } else {
            ESP_LOGW(TAG, "sensor read failed, retry later");
        }

        vTaskDelay(pdMS_TO_TICKS(s_period_ms));

        if (s_reboot) {
            ESP_LOGW(TAG, "reboot requested by hub");
            vTaskDelay(pdMS_TO_TICKS(100));
            esp_restart();
        }
    }
}
