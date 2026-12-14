/**
 * @file espnow_link.c
 * @brief 主机侧 ESP-NOW 链路层：收遥测、管 peer、下发命令。
 *
 * 帧格式来自共享组件 espnow_protocol.h；本文件只做链路与分发。
 * data_process / UI 面向统一的 SensorData_t，不感知线上字节。
 */
#include "comm/espnow_link.h"
#include "comm/ingress.h"
#include "comm/node_monitor.h"
#include "core/api/ui_api.h"
#include "config/app_config.h"

#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>

static const char *TAG = "espnow_link";

typedef struct {
    espnow_frame_t frame;
    uint8_t        src_mac[6];
} rx_item_t;

static const uint8_t s_broadcast[6] = ESPNOW_BROADCAST_ADDR;
static QueueHandle_t s_rx_queue      = NULL;
static uint8_t       s_peer_cnt      = 0;
static uint16_t      s_tx_seq        = 0;
static bool          s_initialized   = false;

/* ------------------------------------------------------------------ */
/* 接收回调：只做长度/CRC 校验 + 入队，不做业务                         */
/* ------------------------------------------------------------------ */
static void espnow_recv_cb(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (info == NULL || data == NULL || len < (int)sizeof(espnow_frame_t)) {
        return;
    }

    rx_item_t item;
    memcpy(&item.frame, data, sizeof(item.frame));
    if (!espnow_frame_valid(&item.frame, (size_t)len)) {
        return;
    }
    memcpy(item.src_mac, info->src_addr, sizeof(item.src_mac));

    if (xQueueSend(s_rx_queue, &item, 0) != pdTRUE) {
        ESP_LOGW(TAG, "rx queue full, frame dropped");
    }
}

/*
 * 确保 Wi-Fi 驱动已初始化并启动在固定信道。
 *
 * NET_ENABLE=0 时不会调用 wifi_keepalive_init，所以这里必须自己把 STA 拉起来；
 * NET_ENABLE=1 时 wifi_keepalive_init 已经初始化过，本函数靠 INVALID_STATE 跳过重复初始化。
 */
static esp_err_t ensure_wifi(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        return err;
    }

    err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") == NULL) {
        esp_netif_create_default_wifi_sta();
    }

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    err = esp_wifi_start();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }

    /* 信道固定为 ESPNOW_CHANNEL(1)。若 NET_ENABLE=1 且路由器不在 1 信道，
     * 这里可能设置失败或导致 STA 断开，因此只告警、不中止。 */
    err = esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "set channel %d failed (%s); keep the router on the same channel",
                 ESPNOW_CHANNEL, esp_err_to_name(err));
    }
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    return ESP_OK;
}

esp_err_t espnow_link_init(void)
{
    s_rx_queue = xQueueCreate(16, sizeof(rx_item_t));
    if (s_rx_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t ret = ensure_wifi();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "WiFi init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    ret = esp_now_init();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        return ret;
    }
    ESP_ERROR_CHECK(esp_now_register_recv_cb(espnow_recv_cb));

    esp_now_peer_info_t peer = { 0 };
    memcpy(peer.peer_addr, s_broadcast, sizeof(s_broadcast));
    peer.channel = ESPNOW_CHANNEL;
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;
    esp_now_add_peer(&peer);

    s_initialized = true;
    node_monitor_init();
    ESP_LOGI(TAG, "ESP-NOW ready (proto v%u, channel=%d)", ESPNOW_PROTO_VER, ESPNOW_CHANNEL);
    return ESP_OK;
}

esp_err_t espnow_link_register_peer(const uint8_t mac[6])
{
    if (!s_initialized || mac == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (esp_now_is_peer_exist(mac)) {
        return ESP_OK;
    }
    if (s_peer_cnt >= ESPNOW_MAX_NODES) {
        return ESP_ERR_INVALID_SIZE;
    }

    esp_now_peer_info_t peer = { 0 };
    memcpy(peer.peer_addr, mac, 6);
    peer.channel = ESPNOW_CHANNEL;
    peer.ifidx   = WIFI_IF_STA;
    peer.encrypt = false;

    esp_err_t ret = esp_now_add_peer(&peer);
    if (ret == ESP_OK) {
        s_peer_cnt++;
        ui_api_notify(UI_EV_PEER);
    }
    return ret;
}

esp_err_t espnow_link_remove_peer(const uint8_t mac[6])
{
    if (!s_initialized || mac == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t ret = esp_now_del_peer(mac);
    if (ret == ESP_OK && s_peer_cnt > 0) {
        s_peer_cnt--;
        ui_api_notify(UI_EV_PEER);
    }
    return ret;
}

uint8_t espnow_link_get_peer_count(void)
{
    return s_peer_cnt;
}

esp_err_t espnow_link_send_cmd(const uint8_t mac[6], uint8_t cmd, int32_t arg)
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    espnow_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = ESPNOW_MSG_CMD;
    frame.seq  = ++s_tx_seq;
    frame.len  = sizeof(cmd_payload_t);

    cmd_payload_t payload = { .cmd = cmd, .arg = arg };
    memcpy(frame.payload, &payload, sizeof(payload));
    espnow_frame_finalize(&frame);

    const uint8_t *dst = (mac != NULL) ? mac : s_broadcast;
    return esp_now_send(dst, (const uint8_t *)&frame, sizeof(frame));
}

/* ------------------------------------------------------------------ */
/* 接收任务                                                            */
/* ------------------------------------------------------------------ */
void espnow_link_task(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "espnow_link_task running on core %d", xPortGetCoreID());

    rx_item_t item;
    while (1) {
        if (xQueueReceive(s_rx_queue, &item, pdMS_TO_TICKS(1000)) == pdTRUE) {
            /* 收到任何帧都说明该从机在线，登记为 peer 以便后续单播命令 */
            espnow_link_register_peer(item.src_mac);

            switch (item.frame.type) {
            case ESPNOW_MSG_TELEMETRY: {
                node_monitor_touch(item.frame.node_id, item.frame.role, item.src_mac);
                SensorData_t snap;
                if (espnow_decode_telemetry(&item.frame, &snap)) {
                    memcpy(snap.src_mac, item.src_mac, sizeof(snap.src_mac));
                    snap.ts_ms = esp_timer_get_time() / 1000;
                    ingress_push(INGRESS_SRC_ESP_NOW, &snap);
                } else {
                    ESP_LOGW(TAG, "bad telemetry payload, node_id=%u role=%u",
                             item.frame.node_id, item.frame.role);
                }
                break;
            }
            case ESPNOW_MSG_ACK: {
                cmd_payload_t ack;
                memcpy(&ack, item.frame.payload, sizeof(ack));
                ESP_LOGI(TAG, "ack cmd=0x%02X status=%ld", ack.cmd, (long)ack.arg);
                break;
            }
            case ESPNOW_MSG_HEARTBEAT:
                node_monitor_touch(item.frame.node_id, item.frame.role, item.src_mac);
                ESP_LOGI(TAG, "heartbeat node_id=%u role=%u",
                         item.frame.node_id, item.frame.role);
                break;
            default:
                ESP_LOGW(TAG, "unknown frame type 0x%02X", item.frame.type);
                break;
            }
        }
#if ESPNOW_SELF_TEST
        else {
            /* 无从机时的自检注入：让下游 data_process / UI 有数据可显示。 */
            static uint16_t self_seq = 0;
            SensorData_t self;
            memset(&self, 0, sizeof(self));
            memset(self.src_mac, 0xFF, 6);
            self.type     = SENSOR_TYPE_ENV;
            self.seq      = ++self_seq;
            self.ts_ms    = esp_timer_get_time() / 1000;
            self.values[0] = 25.0f + (self_seq % 3) * 0.5f;
            self.values[1] = 55.0f;
            self.values[2] = 320.0f;
            self.n_values  = 3;
            ingress_push(INGRESS_SRC_ESP_NOW, &self);
        }
#endif
        /* 每秒调用一次：超时判离线 + 每 10 秒打印在线汇总 */
        node_monitor_tick();
    }
}
