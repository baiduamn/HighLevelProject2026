/**
 * @file mqtt_comm.c
 * @brief 上行通信：MQTT 客户端实现（esp_mqtt）。
 *
 * 消费 xQueue_MqttTx(char*) -> publish(主题) -> free()；
 * 订阅下行 cmd 主题；连接状态同步 NET_BIT_MQTT_READY。
 */
#include "drivers/net/mqtt_comm.h"
#include "core/app_ipc.h"
#include "config/app_config.h"
#include "core/api/ui_api.h"

#include "mqtt_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "stdlib.h"
#include "string.h"

static const char *TAG = "mqtt";

#define MQTT_NVS_NS "mqtt_cfg"   /* NVS 命名空间：MQTT 凭据持久化 */

static esp_mqtt_client_handle_t s_client = NULL;
static mqtt_cfg_t              s_cfg;
static bool                    s_cfg_loaded = false;

/* ------------------------------------------------------------------ */
/* 配置：出厂默认 + NVS 持久化                                        */
/* ------------------------------------------------------------------ */
static void mqtt_cfg_apply_defaults(void)
{
    if (s_cfg_loaded) return;
    memset(&s_cfg, 0, sizeof(s_cfg));

    snprintf(s_cfg.uri, sizeof(s_cfg.uri), "%s", MQTT_BROKER_URI);
    snprintf(s_cfg.user, sizeof(s_cfg.user), "%s", MQTT_USER);
    snprintf(s_cfg.pass, sizeof(s_cfg.pass), "%s", MQTT_PASS);
    snprintf(s_cfg.pub, sizeof(s_cfg.pub), "%s", MQTT_TOPIC_PUB);
    snprintf(s_cfg.sub, sizeof(s_cfg.sub), "%s", MQTT_TOPIC_SUB);
    s_cfg.qos      = MQTT_QOS;
    s_cfg.keepalive = MQTT_KEEPALIVE_S;

    /* NVS 覆盖用户已保存项 */
    nvs_handle_t h;
    if (nvs_open(MQTT_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t sz;
        bool  has = false;
        sz = sizeof(s_cfg.uri);
        if (nvs_get_str(h, "uri", s_cfg.uri, &sz) == ESP_OK) has = true;
        sz = sizeof(s_cfg.user);
        if (nvs_get_str(h, "user", s_cfg.user, &sz) == ESP_OK) has = true;
        sz = sizeof(s_cfg.pass);
        if (nvs_get_str(h, "pass", s_cfg.pass, &sz) == ESP_OK) has = true;
        sz = sizeof(s_cfg.pub);
        if (nvs_get_str(h, "pub", s_cfg.pub, &sz) == ESP_OK) has = true;
        sz = sizeof(s_cfg.sub);
        if (nvs_get_str(h, "sub", s_cfg.sub, &sz) == ESP_OK) has = true;
        int32_t qos = s_cfg.qos, ka = s_cfg.keepalive;
        if (nvs_get_i32(h, "qos", &qos) == ESP_OK) { s_cfg.qos = (int)qos; has = true; }
        if (nvs_get_i32(h, "keepalive", &ka) == ESP_OK) { s_cfg.keepalive = (int)ka; has = true; }
        nvs_close(h);
        if (has) ESP_LOGI(TAG, "MQTT config loaded from NVS");
    }
    s_cfg_loaded = true;
}

static esp_err_t mqtt_cfg_save_nvs(void)
{
    nvs_handle_t h;
    esp_err_t ret = nvs_open(MQTT_NVS_NS, NVS_READWRITE, &h);
    if (ret != ESP_OK) { ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(ret)); return ret; }
    int32_t qos = s_cfg.qos, ka = s_cfg.keepalive;
    nvs_set_str(h, "uri", s_cfg.uri);
    nvs_set_str(h, "user", s_cfg.user);
    nvs_set_str(h, "pass", s_cfg.pass);
    nvs_set_str(h, "pub", s_cfg.pub);
    nvs_set_str(h, "sub", s_cfg.sub);
    nvs_set_i32(h, "qos", qos);
    nvs_set_i32(h, "keepalive", ka);
    ret = nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "MQTT config saved to NVS");
    return ret;
}

/* ------------------------------------------------------------------ */
/* 事件回调：同步连接状态到事件位，CONNECTED 后自动订阅                 */
/* ------------------------------------------------------------------ */
static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    (void)handler_args; (void)base;
    mqtt_cfg_apply_defaults();
    esp_mqtt_event_handle_t e = (esp_mqtt_event_handle_t)event_data;

    switch (event_id) {
    case MQTT_EVENT_CONNECTED:
        xEventGroupSetBits(xEventGroupNet, NET_BIT_MQTT_READY);
        ESP_LOGI(TAG, "MQTT connected, subscribing %s", s_cfg.sub);
        if (s_cfg.sub[0]) esp_mqtt_client_subscribe(s_client, s_cfg.sub, s_cfg.qos);
        break;
    case MQTT_EVENT_DISCONNECTED:
        xEventGroupClearBits(xEventGroupNet, NET_BIT_MQTT_READY);
        ESP_LOGW(TAG, "MQTT disconnected (auto-reconnect in progress)");
        break;
    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "subscribed, msg_id=%d", e->msg_id);
        break;
    case MQTT_EVENT_DATA:
        /* 下行指令：统一转给 UI 接口层，不再依赖 cmd_handler */
        ui_api_on_downlink(e->topic, e->data, e->data_len);
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGW(TAG, "MQTT error, type=%d", e->error_handle ? e->error_handle->error_type : -1);
        break;
    default:
        break;
    }
}

/* ------------------------------------------------------------------ */
/* 客户端生命周期                                                     */
/* ------------------------------------------------------------------ */
static esp_err_t mqtt_create_client(void)
{
    if (s_client) {
        esp_mqtt_client_destroy(s_client);
        s_client = NULL;
        xEventGroupClearBits(xEventGroupNet, NET_BIT_MQTT_READY);
    }

    esp_mqtt_client_config_t cfg = { 0 };
    cfg.broker.address.uri = s_cfg.uri;
    if (s_cfg.user[0]) cfg.credentials.username = s_cfg.user;
    if (s_cfg.pass[0]) cfg.credentials.authentication.password = s_cfg.pass;
    if (s_cfg.keepalive > 0) cfg.session.keepalive = s_cfg.keepalive;
    if (s_cfg.qos < 0) s_cfg.qos = 0;
    if (s_cfg.qos > 2) s_cfg.qos = 2;

    s_client = esp_mqtt_client_init(&cfg);
    if (!s_client) { ESP_LOGE(TAG, "client init failed"); return ESP_FAIL; }
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* 公开接口                                                           */
/* ------------------------------------------------------------------ */
esp_err_t mqtt_comm_init(void)
{
    mqtt_cfg_apply_defaults();
    ESP_LOGI(TAG, "mqtt_comm_init: uri=%s user=%s pub=%s", s_cfg.uri, s_cfg.user, s_cfg.pub);
    return ESP_OK;
}

esp_err_t mqtt_client_set_cfg(const char *uri, const char *user, const char *pass,
                              const char *pub, const char *sub, int qos, int keepalive)
{
    mqtt_cfg_apply_defaults();
    if (uri)  snprintf(s_cfg.uri, sizeof(s_cfg.uri), "%s", uri);
    if (user) snprintf(s_cfg.user, sizeof(s_cfg.user), "%s", user);
    if (pass) snprintf(s_cfg.pass, sizeof(s_cfg.pass), "%s", pass);
    if (pub)  snprintf(s_cfg.pub, sizeof(s_cfg.pub), "%s", pub);
    if (sub)  snprintf(s_cfg.sub, sizeof(s_cfg.sub), "%s", sub);
    if (qos >= 0 && qos <= 2) s_cfg.qos = qos;
    if (keepalive > 0) s_cfg.keepalive = keepalive;
    return mqtt_cfg_save_nvs();
}

void mqtt_client_get_cfg(mqtt_cfg_t *out)
{
    mqtt_cfg_apply_defaults();
    if (out) *out = s_cfg;
}

esp_err_t mqtt_client_reconnect(void)
{
    mqtt_cfg_apply_defaults();
    esp_err_t ret = mqtt_create_client();
    if (ret != ESP_OK) return ret;
    ret = esp_mqtt_client_start(s_client);
    if (ret != ESP_OK) ESP_LOGE(TAG, "client start failed: %s", esp_err_to_name(ret));
    return ret;
}

bool mqtt_is_connected(void)
{
    return (xEventGroupGetBits(xEventGroupNet) & NET_BIT_MQTT_READY) != 0;
}

/* ------------------------------------------------------------------ */
/* 任务：消费 xQueue_MqttTx 并 publish                                 */
/* ------------------------------------------------------------------ */
void mqtt_comm_task(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "mqtt_comm_task running on core %d", xPortGetCoreID());

    /* 等待 WiFi 建链后再首次连接 broker，避免开机无路由的无效重连刷屏。
     * 此后若断线，esp_mqtt 会自动重连，无需手动触发。 */
    xEventGroupWaitBits(xEventGroupNet, NET_BIT_CONNECTED,
                        pdFALSE, pdTRUE, portMAX_DELAY);
    mqtt_client_reconnect();

    char *json = NULL;
    while (1) {
        if (xQueueReceive(xQueue_MqttTx, &json, pdMS_TO_TICKS(1000)) == pdTRUE) {
            if (!json) continue;
            if (mqtt_is_connected()) {
                int msg_id = esp_mqtt_client_publish(s_client, s_cfg.pub, json, 0, s_cfg.qos, 0);
                if (msg_id < 0) {
                    ESP_LOGW(TAG, "publish failed msg_id=%d", msg_id);
                } else {
                    ESP_LOGI(TAG, "published(%d) to %s", msg_id, s_cfg.pub);
                }
            } else {
                ESP_LOGW(TAG, "MQTT not connected, drop: %s", json);
            }
            free(json); /* 队列持有的是堆上指针，发送完必须释放 */
        }
    }
}