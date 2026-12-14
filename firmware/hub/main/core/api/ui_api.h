/**
 * @file ui_api.h
 * @brief 主逻辑对 UI 的唯一接口：状态快照、参数设置、事件订阅。
 *
 * 约定：
 *  1. UI 侧只 include 本头文件，不直接引用 core/comm/drivers 内部头。
 *  2. 任何 lv_obj_t 操作必须在 esp_lv_adapter_lock()/unlock() 之间。
 *  3. 回调运行在业务任务上下文，只能置脏标志，不能碰 LVGL 对象。
 *  4. 所有 setter 返回 esp_err_t，NVS 持久化由接口层负责。
 */
#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>
#include "espnow_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/** UI 只读状态快照：一次拷贝拿到全部显示所需数据 */
typedef struct {
    bool         wifi_connected;
    bool         mqtt_connected;
    bool         alarm_active;
    bool         has_latest;      /* latest 是否有效 */
    uint8_t      peer_count;      /* 在册从机数 */
    uint8_t      node_online_mask;/* bit0=node1 在线 ... bit7=node8 在线 */
    SensorData_t latest;          /* 最新一帧遥测 */
} ui_status_t;

typedef enum {
    UI_EV_SENSOR = 0,   /* 收到新遥测 */
    UI_EV_NET,          /* WiFi / MQTT 状态变化或云端下行 */
    UI_EV_ALARM,        /* 告警锁存变化 */
    UI_EV_PEER,         /* 从机上/下线 */
    UI_EV_MAX,
} ui_event_t;

typedef void (*ui_event_cb_t)(ui_event_t ev, void *ctx);

/* ---------------- 生命周期 / 读状态 ---------------- */
esp_err_t ui_api_init(void);
esp_err_t ui_api_get_snapshot(ui_status_t *out);

/* ---------------- 事件订阅 ---------------- */
/** 注册业务事件回调（最多 4 个）。回调里只置脏标志，不要操作 LVGL。 */
esp_err_t ui_api_register_cb(ui_event_cb_t cb, void *ctx);
/** 业务侧调用：状态变化时通知 UI。 */
void ui_api_notify(ui_event_t ev);

/* ---------------- 设置类（UI -> 业务） ---------------- */
esp_err_t ui_api_set_wifi(const char *ssid, const char *pass);
esp_err_t ui_api_set_mqtt(const char *uri, const char *pub_topic);
esp_err_t ui_api_set_smtp(const char *server, int port, const char *user,
                          const char *pass, const char *from, const char *to);
esp_err_t ui_api_set_threshold(float temp_hi, float vib_amp);
void      ui_api_get_threshold(float *temp_hi, float *vib_amp);
esp_err_t ui_api_send_mail(const char *subject, const char *body);
esp_err_t ui_api_send_node_cmd(const uint8_t mac[6], uint8_t cmd, int32_t arg);
esp_err_t ui_api_clear_alarm(void);

/* ---------------- 云端下行转发（mqtt_comm 调用） ---------------- */
void ui_api_on_downlink(const char *topic, const char *data, int len);

#ifdef __cplusplus
}
#endif
