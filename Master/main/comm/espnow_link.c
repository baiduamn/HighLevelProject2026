/**
 * @file espnow_link.c
 * @brief 主机侧 ESP-NOW 链路层最小实现（骨架，约 120 行）。
 *
 * 数据流：recv_cb(短) -> s_rx_queue -> espnow_link_task(按帧类型分发)
 *                              TELEMETRY -> ingress_push -> data_process
 *                              ACK       -> 仅打日志
 *
 * 依赖顺序：wifi_keepalive_init() 先跑；本模块只补 STA 启停 + esp_now 层。
 */
#include "comm/espnow_link.h"
#include "comm/ingress.h"
#include "core/api/ui_api.h"
#include "config/app_config.h"

#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>

static const char *TAG = "espnow_link";

static const uint8_t  s_broadcast[6] = ESPNOW_BROADCAST_ADDR;
static QueueHandle_t  s_rx_queue     = NULL;
static uint8_t        s_peer_cnt     = 0;
static uint16_t       s_tx_seq       = 0;
static bool           s_initialized  = false;

/* ------------------------------------------------------------------ */
/* 接收回调：运行在 WiFi 任务上下文，只做校验 + 入队，不做业务           */
/* ------------------------------------------------------------------ */
static void espnow_recv_cb(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    (void)info;
    if (data == NULL || len < (int)sizeof(espnow_frame_t)) {
        return;
    }
    espnow_frame_t frame;
    memcpy(&frame, data, sizeof(frame));
    if (frame.magic != ESPNOW_FRAME_MAGIC || frame.ver != ESPNOW_PROTO_VER) {
        ESP_LOGW(TAG, "drop frame: magic=0x%04X ver=%u", frame.magic, frame.ver);
        return;
    }
    if (xQueueSend(s_rx_queue, &frame, 0) != pdTRUE) {
        ESP_LOGW(TAG, "rx queue full, frame dropped");
    }
}

esp_err_t espnow_link_init(void)
{
    s_rx_queue = xQueueCreate(16, sizeof(espnow_frame_t));
    if (s_rx_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    /* WiFi 驱动已由 wifi_keepalive_init 初始化，此处设为 STA 并幂等启动 */
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    esp_err_t ret = esp_wifi_start();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(ret);
    }

    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(espnow_recv_cb));

    /* 广播 peer：接收同信道任意从机的广播帧 */
    esp_now_peer_info_t peer = { 0 };
    memcpy(peer.peer_addr, s_broadcast, 6);
    peer.channel  = ESPNOW_CHANNEL;
    peer.ifidx    = WIFI_IF_STA;
    peer.encrypt  = false;          /* 当前使用明文；TODO(T3): 加 PMK/LMK 加密 */
    esp_now_add_peer(&peer);

    s_initialized = true;
    ESP_LOGI(TAG, "ESP-NOW ready (channel=%d), waiting for slave frames", ESPNOW_CHANNEL);
    return ESP_OK;
}

esp_err_t espnow_link_register_peer(const uint8_t mac[6])
{
    if (!s_initialized || mac == NULL) return ESP_ERR_INVALID_STATE;
    if (s_peer_cnt >= ESPNOW_MAX_PEER) return ESP_ERR_INVALID_SIZE;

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
    if (!s_initialized || mac == NULL) return ESP_ERR_INVALID_STATE;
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
    if (!s_initialized) return ESP_ERR_INVALID_STATE;

    espnow_frame_t f;
    memset(&f, 0, sizeof(f));
    f.magic = ESPNOW_FRAME_MAGIC;
    f.ver   = ESPNOW_PROTO_VER;
    f.type  = ESPNOW_FRAME_CMD;
    f.len   = sizeof(espnow_cmd_payload_t);
    f.seq   = ++s_tx_seq;
    esp_wifi_get_mac(WIFI_IF_STA, f.src_mac);
    f.payload.cmd.cmd = cmd;
    f.payload.cmd.arg = arg;

    const uint8_t *dst = (mac != NULL) ? mac : s_broadcast;
    return esp_now_send(dst, (const uint8_t *)&f, sizeof(f));
}

/* ------------------------------------------------------------------ */
/* 接收任务                                                            */
/* ------------------------------------------------------------------ */
void espnow_link_task(void *pvParameters)
{
    (void)pvParameters;
    ESP_LOGI(TAG, "espnow_link_task running on core %d", xPortGetCoreID());

    espnow_frame_t frame;
    while (1) {
        if (xQueueReceive(s_rx_queue, &frame, pdMS_TO_TICKS(1000)) == pdTRUE) {
            switch (frame.type) {
            case ESPNOW_FRAME_TELEMETRY:
                ingress_push(INGRESS_SRC_ESP_NOW, &frame.payload.telemetry);
                ESP_LOGI(TAG, "recv src=" MACSTR " type=%d seq=%u",
                         MAC2STR(frame.payload.telemetry.src_mac),
                         (int)frame.payload.telemetry.type,
                         (unsigned)frame.payload.telemetry.seq);
                break;
            case ESPNOW_FRAME_ACK:
                ESP_LOGI(TAG, "ack cmd=0x%02X status=%ld",
                         frame.payload.cmd.cmd, (long)frame.payload.cmd.arg);
                break;
            default:
                ESP_LOGW(TAG, "unknown frame type 0x%02X", frame.type);
                break;
            }
        }
#if ESPNOW_SELF_TEST
        else {
            /* 无从机时的自检注入：让下游 data_process / UI 有数据可显示。
             * 接上真实从机后把 ESPNOW_SELF_TEST 置 0。 */
            static uint16_t self_seq = 0;
            SensorData_t self;
            memset(&self, 0, sizeof(self));
            memset(self.src_mac, 0xFF, 6);
            self.type     = NODE_TEMP_HUM;
            self.seq      = ++self_seq;
            self.ts_ms    = esp_timer_get_time() / 1000;
            self.values[0] = 25.0f + (self_seq % 3) * 0.5f;
            self.values[1] = 55.0f;
            self.n_values  = 2;
            ingress_push(INGRESS_SRC_ESP_NOW, &self);
        }
#endif
    }
}
