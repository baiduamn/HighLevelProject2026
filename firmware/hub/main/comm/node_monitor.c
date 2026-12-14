#include "comm/node_monitor.h"

#include <string.h>

#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"

#include "core/api/ui_api.h"

static const char *TAG = "node_monitor";

typedef struct {
    bool     seen;
    bool     online;
    uint8_t  role;
    uint8_t  mac[6];
    int64_t  last_seen_us;
} node_state_t;

static node_state_t s_nodes[ESPNOW_MAX_NODES + 1]; /* 下标 1..ESPNOW_MAX_NODES */
static int64_t      s_last_status_us = 0;

static const char *role_name(uint8_t role)
{
    switch (role) {
    case NODE_ROLE_ENV:   return "ENV";
    case NODE_ROLE_POWER: return "POWER";
    default:              return "?";
    }
}

esp_err_t node_monitor_init(void)
{
    memset(s_nodes, 0, sizeof(s_nodes));
    s_last_status_us = esp_timer_get_time();
    return ESP_OK;
}

void node_monitor_touch(uint8_t node_id, uint8_t role, const uint8_t mac[6])
{
    if (node_id < 1 || node_id > ESPNOW_MAX_NODES || mac == NULL) {
        return;
    }

    node_state_t *n = &s_nodes[node_id];
    bool was_online = n->online;

    n->seen = true;
    n->online = true;
    n->role = role;
    memcpy(n->mac, mac, sizeof(n->mac));
    n->last_seen_us = esp_timer_get_time();

    if (!was_online) {
        ESP_LOGI(TAG, "[ONLINE]  node %u (%s) mac=" MACSTR,
                 (unsigned)node_id, role_name(role), MAC2STR(mac));
        ui_api_notify(UI_EV_PEER);
    }
}

void node_monitor_tick(void)
{
    const int64_t now = esp_timer_get_time();

    for (int id = 1; id <= ESPNOW_MAX_NODES; id++) {
        node_state_t *n = &s_nodes[id];
        if (n->online && (now - n->last_seen_us) > NODE_OFFLINE_TIMEOUT_US) {
            n->online = false;
            ESP_LOGW(TAG, "[OFFLINE] node %d (%s) mac=" MACSTR,
                     id, role_name(n->role), MAC2STR(n->mac));
            ui_api_notify(UI_EV_PEER);
        }
    }

    /* 每 10 秒打印一次在线汇总，方便串口观察 */
    if ((now - s_last_status_us) >= (10 * 1000 * 1000)) {
        s_last_status_us = now;
        bool any = false;
        for (int id = 1; id <= ESPNOW_MAX_NODES; id++) {
            if (s_nodes[id].seen) {
                any = true;
                ESP_LOGI(TAG, "[STATUS] node %d (%s): %s",
                         id, role_name(s_nodes[id].role),
                         s_nodes[id].online ? "ONLINE" : "OFFLINE");
            }
        }
        if (!any) {
            ESP_LOGI(TAG, "[STATUS] no node seen yet");
        }
    }
}

bool node_monitor_is_online(uint8_t node_id)
{
    if (node_id < 1 || node_id > ESPNOW_MAX_NODES) {
        return false;
    }
    return s_nodes[node_id].online;
}

uint8_t node_monitor_online_mask(void)
{
    uint8_t mask = 0;
    for (int id = 1; id <= ESPNOW_MAX_NODES; id++) {
        if (s_nodes[id].online) {
            mask |= (uint8_t)(1u << (id - 1));
        }
    }
    return mask;
}
