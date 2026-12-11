#include "espnow_link.h"

#include <string.h>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "nvs_flash.h"

static const char *TAG = "espnow_link";

static const uint8_t s_broadcast[6] = ESPNOW_BROADCAST_ADDR;
static espnow_link_rx_cb_t s_rx_cb = NULL;

static esp_err_t nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

static esp_err_t ensure_peer(const uint8_t mac[6])
{
    if (esp_now_is_peer_exist(mac)) {
        return ESP_OK;
    }
    esp_now_peer_info_t peer = {
        .channel = ESPNOW_CHANNEL,
        .ifidx   = WIFI_IF_STA,
        .encrypt = false,
    };
    memcpy(peer.peer_addr, mac, ESP_NOW_ETH_ALEN);
    return esp_now_add_peer(&peer);
}

static esp_err_t send_frame(const uint8_t dst_mac[6], espnow_frame_t *frame)
{
    espnow_frame_finalize(frame);

    const uint8_t *dst = s_broadcast;
    if (dst_mac != NULL) {
        esp_err_t err = ensure_peer(dst_mac);
        if (err != ESP_OK) {
            return err;
        }
        dst = dst_mac;
    }
    return esp_now_send(dst, (const uint8_t *)frame, sizeof(*frame));
}

/* 运行在 Wi-Fi 任务：只做校验和转发，绝不阻塞 */
static void espnow_recv_cb(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    if (info == NULL || data == NULL || s_rx_cb == NULL) {
        return;
    }

    espnow_frame_t frame;
    memcpy(&frame, data, sizeof(frame));
    if (!espnow_frame_valid(&frame, (size_t)len)) {
        return;
    }

    s_rx_cb(&frame, info->src_addr);
}

esp_err_t espnow_link_init(void)
{
    esp_err_t err = nvs_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_ERROR_CHECK(esp_netif_init());
    esp_err_t ev = esp_event_loop_create_default();
    if (ev != ESP_OK && ev != ESP_ERR_INVALID_STATE) {
        return ev;
    }
    if (esp_netif_get_handle_from_ifkey("WIFI_STA_DEF") == NULL) {
        esp_netif_create_default_wifi_sta();
    }

    wifi_init_config_t wifi_cfg = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&wifi_cfg);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    err = esp_wifi_start();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    ESP_ERROR_CHECK(esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

    err = esp_now_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    ESP_ERROR_CHECK(esp_now_register_recv_cb(espnow_recv_cb));
    ESP_ERROR_CHECK(ensure_peer(s_broadcast));

    uint8_t mac[6];
    if (esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK) {
        ESP_LOGI(TAG, "Local MAC: " MACSTR ", channel: %d",
                 MAC2STR(mac), ESPNOW_CHANNEL);
    }
    return ESP_OK;
}

esp_err_t espnow_link_set_rx_cb(espnow_link_rx_cb_t cb)
{
    s_rx_cb = cb;
    return ESP_OK;
}

esp_err_t espnow_link_send_telemetry(uint8_t node_id, uint8_t role, uint16_t seq,
                                     const SensorData_t *data)
{
    espnow_frame_t frame;
    if (!espnow_encode_telemetry(node_id, role, seq, data, &frame)) {
        return ESP_ERR_INVALID_ARG;
    }
    return send_frame(NULL, &frame);
}

esp_err_t espnow_link_send_cmd(const uint8_t dst_mac[6], uint8_t cmd, int32_t arg)
{
    espnow_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = ESPNOW_MSG_CMD;
    frame.len  = sizeof(cmd_payload_t);

    cmd_payload_t payload = { .cmd = cmd, .arg = arg };
    memcpy(frame.payload, &payload, sizeof(payload));

    return send_frame(dst_mac, &frame);
}

esp_err_t espnow_link_send_ack(const uint8_t dst_mac[6], uint8_t cmd, int32_t status)
{
    espnow_frame_t frame;
    memset(&frame, 0, sizeof(frame));
    frame.type = ESPNOW_MSG_ACK;
    frame.len  = sizeof(cmd_payload_t);

    cmd_payload_t payload = { .cmd = cmd, .arg = status };
    memcpy(frame.payload, &payload, sizeof(payload));

    return send_frame(dst_mac, &frame);
}
