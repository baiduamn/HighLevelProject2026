/**
 * @file wifi_keepalive.c
 * @brief Wi-Fi STA 真实实现：事件回调驱动连接/重连，维护 NET_BIT_CONNECTED。
 *        连接成功后凭据持久化到 NVS，开机自动回连。
 */
#include "drivers/net/wifi_keepalive.h"
#include "core/api/ui_api.h"
#include "config/app_config.h"
#include "core/app_ipc.h"

#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include <string.h>

static const char *TAG = "wifi";

static bool   s_wifi_started    = false;
static bool   s_user_disconnect = false;   /* 用户主动断开，阻止自动重连 */
static int    s_retry_count     = 0;
static char   s_ssid[33]         = {0};
static char   s_pass[64]         = {0};
static esp_netif_t *s_sta_netif  = NULL;

/* ------------------------------------------------------------------ */
/* NVS 凭据读写                                                        */
/* ------------------------------------------------------------------ */
static esp_err_t save_creds_to_nvs(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    esp_err_t ret = nvs_open(WIFI_NVS_NS, NVS_READWRITE, &h);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(ret));
        return ret;
    }
    nvs_set_str(h, "ssid", ssid);
    nvs_set_str(h, "pass", pass ? pass : "");
    ret = nvs_commit(h);
    nvs_close(h);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "WiFi credentials saved to NVS");
    }
    return ret;
}

esp_err_t wifi_keepalive_load_creds(char *out_ssid, size_t ssid_len,
                                     char *out_pass, size_t pass_len)
{
    nvs_handle_t h;
    esp_err_t ret = nvs_open(WIFI_NVS_NS, NVS_READONLY, &h);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = nvs_get_str(h, "ssid", out_ssid, &ssid_len);
    if (ret != ESP_OK) {
        nvs_close(h);
        return ret;
    }
    ret = nvs_get_str(h, "pass", out_pass, &pass_len);
    nvs_close(h);
    return ret;
}

esp_err_t wifi_keepalive_erase_creds(void)
{
    nvs_handle_t h;
    esp_err_t ret = nvs_open(WIFI_NVS_NS, NVS_READWRITE, &h);
    if (ret != ESP_OK) {
        return ret;
    }
    nvs_erase_key(h, "ssid");
    nvs_erase_key(h, "pass");
    ret = nvs_commit(h);
    nvs_close(h);
    ESP_LOGI(TAG, "WiFi credentials erased from NVS");
    return ret;
}

/* ------------------------------------------------------------------ */
/* 事件回调                                                            */
/* ------------------------------------------------------------------ */
static void wifi_event_handler(void *arg, esp_event_base_t event_base,
                               int32_t event_id, void *event_data)
{
    (void)arg;

    if (event_base == WIFI_EVENT) {
        switch (event_id) {
        case WIFI_EVENT_STA_START:
            ESP_LOGI(TAG, "STA started, connecting...");
            esp_wifi_connect();
            break;

        case WIFI_EVENT_STA_CONNECTED:
            ESP_LOGI(TAG, "WiFi associated with '%s'", s_ssid);
            break;

        case WIFI_EVENT_STA_DISCONNECTED: {
            xEventGroupClearBits(xEventGroupNet, NET_BIT_CONNECTED);
            ui_api_notify(UI_EV_NET);

            if (s_user_disconnect) {
                ESP_LOGI(TAG, "disconnected by user, skip reconnect");
                break;
            }
            if (s_retry_count < WIFI_MAX_RETRY) {
                s_retry_count++;
                ESP_LOGW(TAG, "disconnected, retry %d/%d", s_retry_count, WIFI_MAX_RETRY);
                esp_wifi_connect();
            } else {
                ESP_LOGE(TAG, "connect failed after %d retries", s_retry_count);
                s_retry_count = 0;
            }
            break;
        }
        default:
            break;
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        s_retry_count = 0;
        xEventGroupSetBits(xEventGroupNet, NET_BIT_CONNECTED);

        const ip_event_got_ip_t *event = (const ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));

        /* 连接成功：凭据持久化到 NVS */
        save_creds_to_nvs(s_ssid, s_pass);

        ui_api_notify(UI_EV_NET);
    }
}

/* ------------------------------------------------------------------ */
/* 公共 API                                                            */
/* ------------------------------------------------------------------ */
esp_err_t wifi_keepalive_init(void)
{
    ESP_LOGI(TAG, "wifi_keepalive_init()");

    /* NVS：WiFi 校准数据依赖 */
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    /* Netif + 默认事件循环 */
    ESP_ERROR_CHECK(esp_netif_init());
    ret = esp_event_loop_create_default();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(ret);
    }

    /* 创建默认 STA 接口 */
    s_sta_netif = esp_netif_create_default_wifi_sta();

    /* WiFi 驱动初始化 */
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    /* 注册事件 */
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                               &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                               &wifi_event_handler, NULL));

    /* 尝试从 NVS 加载已保存的凭据，自动回连 */
    char saved_ssid[33] = {0};
    char saved_pass[64] = {0};
    ret = wifi_keepalive_load_creds(saved_ssid, sizeof(saved_ssid),
                                    saved_pass, sizeof(saved_pass));
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "found saved WiFi '%s', auto-connecting...", saved_ssid);
        wifi_keepalive_set_and_connect(saved_ssid, saved_pass);
    } else if (strcmp(WIFI_SSID, "your_ssid") != 0) {
        /* 骨架便捷路径：填了 app_config.h 就直接用默认凭据连，不需要 CLI */
        ESP_LOGI(TAG, "connecting with app_config.h defaults: '%s'", WIFI_SSID);
        wifi_keepalive_set_and_connect(WIFI_SSID, WIFI_PASS);
    } else {
        ESP_LOGW(TAG, "no WiFi credentials: edit WIFI_SSID/WIFI_PASS in app_config.h "
                      "or call ui_api_set_wifi() from the Setting screen");
    }

    return ESP_OK;
}

esp_err_t wifi_keepalive_set_and_connect(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }

    /* 保存凭据到内部变量（连接成功后再持久化到 NVS） */
    strncpy(s_ssid, ssid, sizeof(s_ssid) - 1);
    s_ssid[sizeof(s_ssid) - 1] = '\0';
    strncpy(s_pass, password ? password : "", sizeof(s_pass) - 1);
    s_pass[sizeof(s_pass) - 1] = '\0';

    s_user_disconnect = false;
    s_retry_count = 0;

    /* 组装配置 */
    wifi_config_t wifi_cfg = { 0 };
    strncpy((char *)wifi_cfg.sta.ssid, ssid, sizeof(wifi_cfg.sta.ssid) - 1);
    if (password && password[0] != '\0') {
        strncpy((char *)wifi_cfg.sta.password, password, sizeof(wifi_cfg.sta.password) - 1);
    }
    wifi_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg));

    if (!s_wifi_started) {
        ESP_ERROR_CHECK(esp_wifi_start());
        s_wifi_started = true;
        ESP_LOGI(TAG, "WiFi started, connecting to '%s'...", s_ssid);
    } else {
        /* 已启动，直接重连 */
        esp_wifi_disconnect();  /* 先清旧连接 */
        esp_wifi_connect();
        ESP_LOGI(TAG, "Reconnecting to '%s'...", s_ssid);
    }

    return ESP_OK;
}

esp_err_t wifi_keepalive_disconnect(void)
{
    s_user_disconnect = true;
    s_retry_count = WIFI_MAX_RETRY;
    xEventGroupClearBits(xEventGroupNet, NET_BIT_CONNECTED);

    if (s_wifi_started) {
        esp_wifi_disconnect();
    }
    ESP_LOGI(TAG, "WiFi disconnected by user");
    return ESP_OK;
}

bool wifi_keepalive_is_connected(void)
{
    return (xEventGroupGetBits(xEventGroupNet) & NET_BIT_CONNECTED) != 0;
}

void wifi_keepalive_task(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "wifi_keepalive_task running on core %d", xPortGetCoreID());

    while (1) {
        /* 事件驱动为主，此任务仅做保活心跳 */
        vTaskDelay(pdMS_TO_TICKS(TASK_PERIOD_MS));
    }
}