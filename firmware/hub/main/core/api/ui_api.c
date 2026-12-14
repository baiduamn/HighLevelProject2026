/**
 * @file ui_api.c
 * @brief UI 接口层：把散落在各模块的状态/设置收口成一套稳定接口。
 */
#include "core/api/ui_api.h"
#include "config/app_config.h"
#include "core/app_ipc.h"
#include "drivers/net/wifi_keepalive.h"
#include "drivers/net/mqtt_comm.h"
#include "drivers/net/smtp_client.h"
#include "core/data_process.h"
#include "core/alert.h"
#include "comm/espnow_link.h"
#include "comm/node_monitor.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "ui_api";

#define UI_API_MAX_CB 4

typedef struct {
    ui_event_cb_t cb;
    void         *ctx;
} ui_cb_slot_t;

static ui_cb_slot_t     s_cbs[UI_API_MAX_CB];
static SemaphoreHandle_t s_lock = NULL;
static float             s_temp_hi = ALARM_TH_TEMP_HI;
static float             s_vib_amp = ALARM_TH_VIB_AMP;

esp_err_t ui_api_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) return ESP_ERR_NO_MEM;
    memset(s_cbs, 0, sizeof(s_cbs));
    ESP_LOGI(TAG, "ui_api ready: UI 侧只需要 include ui_api.h");
    return ESP_OK;
}

esp_err_t ui_api_get_snapshot(ui_status_t *out)
{
    if (out == NULL) return ESP_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));

    out->wifi_connected = wifi_keepalive_is_connected();
    out->mqtt_connected = mqtt_is_connected();
    out->alarm_active   = alert_is_active();
    out->peer_count     = espnow_link_get_peer_count();
    out->node_online_mask = node_monitor_online_mask();
    out->has_latest     = (data_process_get_latest(&out->latest) == ESP_OK);
    return ESP_OK;
}

esp_err_t ui_api_register_cb(ui_event_cb_t cb, void *ctx)
{
    if (cb == NULL || s_lock == NULL) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    esp_err_t ret = ESP_ERR_NO_MEM;
    for (int i = 0; i < UI_API_MAX_CB; i++) {
        if (s_cbs[i].cb == NULL) {
            s_cbs[i].cb  = cb;
            s_cbs[i].ctx = ctx;
            ret = ESP_OK;
            break;
        }
    }
    xSemaphoreGive(s_lock);
    return ret;
}

void ui_api_notify(ui_event_t ev)
{
    if (s_lock == NULL || ev >= UI_EV_MAX) return;
    /* 拷一份再解锁调用，避免回调里再次注册导致死锁 */
    ui_cb_slot_t snapshot[UI_API_MAX_CB];
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(snapshot, s_cbs, sizeof(snapshot));
    xSemaphoreGive(s_lock);

    for (int i = 0; i < UI_API_MAX_CB; i++) {
        if (snapshot[i].cb) snapshot[i].cb(ev, snapshot[i].ctx);
    }
}

/* ---------------- 设置类 ---------------- */

esp_err_t ui_api_set_wifi(const char *ssid, const char *pass)
{
#if !NET_ENABLE
    (void)ssid; (void)pass;
    return ESP_ERR_NOT_SUPPORTED;
#else
    return wifi_keepalive_set_and_connect(ssid, pass);
#endif
}

esp_err_t ui_api_set_mqtt(const char *uri, const char *pub_topic)
{
#if !NET_ENABLE
    (void)uri; (void)pub_topic;
    return ESP_ERR_NOT_SUPPORTED;
#else
    esp_err_t ret = mqtt_client_set_cfg(uri, NULL, NULL, pub_topic, NULL, 0, 0);
    if (ret != ESP_OK) return ret;
    return mqtt_client_reconnect();
#endif
}

esp_err_t ui_api_set_smtp(const char *server, int port, const char *user,
                          const char *pass, const char *from, const char *to)
{
#if !NET_ENABLE
    (void)server; (void)port; (void)user; (void)pass; (void)from; (void)to;
    return ESP_ERR_NOT_SUPPORTED;
#else
    return smtp_client_set_creds(server, port, SMTP_SSL_465,
                                 user, pass, from, to);
#endif
}

esp_err_t ui_api_set_threshold(float temp_hi, float vib_amp)
{
    if (s_lock == NULL) return ESP_ERR_INVALID_STATE;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_temp_hi = temp_hi;
    s_vib_amp = vib_amp;
    xSemaphoreGive(s_lock);
    /* TODO(T7): 把阈值接到 data_process_task 的判断里并触发 alert_raise() */
    return ESP_OK;
}

void ui_api_get_threshold(float *temp_hi, float *vib_amp)
{
    if (s_lock == NULL) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (temp_hi) *temp_hi = s_temp_hi;
    if (vib_amp) *vib_amp = s_vib_amp;
    xSemaphoreGive(s_lock);
}

esp_err_t ui_api_send_mail(const char *subject, const char *body)
{
#if !NET_ENABLE
    (void)subject; (void)body;
    return ESP_ERR_NOT_SUPPORTED;
#else
    char auto_body[192];
    if (body == NULL) {
        SensorData_t s;
        if (data_process_get_latest(&s) == ESP_OK) {
            snprintf(auto_body, sizeof(auto_body),
                     "seq=%u type=%d v0=%.2f v1=%.2f",
                     (unsigned)s.seq, (int)s.type,
                     (double)s.values[0], (double)s.values[1]);
        } else {
            snprintf(auto_body, sizeof(auto_body), "no sensor data yet");
        }
        body = auto_body;
    }
    return smtp_send_mail(subject ? subject : "ESP32 skeleton", body, false);
#endif
}

esp_err_t ui_api_send_node_cmd(const uint8_t mac[6], uint8_t cmd, int32_t arg)
{
    return espnow_link_send_cmd(mac, cmd, arg);
}

esp_err_t ui_api_clear_alarm(void)
{
    return alert_clear();
}

void ui_api_on_downlink(const char *topic, const char *data, int len)
{
    ESP_LOGI(TAG, "cloud downlink [%s]: %.*s", topic ? topic : "-", len, data ? data : "");
    /* TODO(T8): 在这里解析 JSON 并转成 ui_api_set_* 调用，
     * 就能实现「云端下发 = 界面设置」同源效果。 */
    ui_api_notify(UI_EV_NET);
}
