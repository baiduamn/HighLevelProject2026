/**
 * @file wifi_keepalive.h
 * @brief 上行网络：Wi-Fi STA 连接与断线自动重连。
 *
 * 初始化网络栈（nvs/netif/event loop/wifi driver），但不自动连接。
 * 由 CLI 或业务层调用 wifi_keepalive_set_and_connect() 注入凭据并连接。
 * 事件回调维护 NET_BIT_CONNECTED，断线自动退避重连。
 */
#pragma once

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化网络栈（nvs/netif/event loop/wifi driver），不连接。 */
esp_err_t wifi_keepalive_init(void);

/** 设置 SSID/密码并启动连接。password 可为 NULL（表示开放网络）。 */
esp_err_t wifi_keepalive_set_and_connect(const char *ssid, const char *password);

/** 断开并阻止自动重连（需重新调用 set_and_connect 才会恢复）。 */
esp_err_t wifi_keepalive_disconnect(void);

/** 是否已连接并拿到 IP。 */
bool wifi_keepalive_is_connected(void);

/** 从 NVS 读取已保存的凭据。out_ssid/out_pass 由调用方提供缓冲区。
 *  @return ESP_OK 有保存且读取成功，ESP_ERR_NVS_NOT_FOUND 无保存。 */
esp_err_t wifi_keepalive_load_creds(char *out_ssid, size_t ssid_len,
                                     char *out_pass, size_t pass_len);

/** 删除 NVS 中保存的凭据。 */
esp_err_t wifi_keepalive_erase_creds(void);

/** 保活任务。绑定 APP_CORE_NET。 */
void wifi_keepalive_task(void *pvParameters);

#ifdef __cplusplus
}
#endif