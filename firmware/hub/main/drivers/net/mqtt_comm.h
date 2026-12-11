/**
 * @file mqtt_comm.h
 * @brief 上行通信：MQTT 客户端（esp_mqtt）。
 *
 * 仅负责“发送/订阅”，禁止在 MQTT 任务内做任何复杂业务运算。
 * - 消费 xQueue_MqttTx 中的 char*（cJSON 串，data_process 生成）逐个 publish，发送后 free()。
 * - 连接状态同步到 NET_BIT_MQTT_READY 事件位。
 * - broker 地址/凭据/主题可用 CLI `mqtt config` 配置并持久化到 NVS（mqtt_cfg）。
 */
#pragma once

#include "esp_err.h"
#include "stdbool.h"

#ifdef __cplusplus
extern "C" {
#endif

/** MQTT 运行期配置结构（默认 app_config.h -> 被 NVS 覆盖） */
typedef struct {
    char uri[160];   /* mqtt://host:port */
    char user[64];
    char pass[64];
    char pub[96];    /* 发布主题 */
    char sub[96];    /* 订阅主题 */
    int  qos;
    int  keepalive;  /* 秒 */
} mqtt_cfg_t;

/** 初始化：载入默认+NVS 配置。须在创建 MQTT 任务前调用。 */
esp_err_t mqtt_comm_init(void);

/** MQTT 任务。绑定 APP_CORE_NET。 */
void mqtt_comm_task(void *pvParameters);

/** 应用/更新运行期配置并持久化到 NVS。可传 NULL 保持原值。
 *  qos/keepalive 传 0 表示不修改。 */
esp_err_t mqtt_client_set_cfg(const char *uri, const char *user, const char *pass,
                              const char *pub, const char *sub, int qos, int keepalive);

/** 读取当前生效配置到各缓冲区（供 CLI 展示），null 参数跳过。 */
void mqtt_client_get_cfg(mqtt_cfg_t *out);

/** 用当前配置重建并启动客户端（改完配置后调用以生效）。
 *  断开时 esp_mqtt 会自动重连，无需手动调用。 */
esp_err_t mqtt_client_reconnect(void);

/** 当前是否已连接（未初始化/断开返回 false）。 */
bool mqtt_is_connected(void);

#ifdef __cplusplus
}
#endif