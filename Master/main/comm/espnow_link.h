/**
 * @file espnow_link.h
 * @brief 主机侧 ESP-NOW 链路层：收遥测、管 peer、下发命令。
 *
 * 依赖顺序：wifi_keepalive_init() 必须先跑（它初始化 WiFi 驱动与 NVS），
 * 本模块只负责「确保 STA 已启动」+ esp_now 层。
 *
 * UI 侧：不要直接调本头文件，统一走 ui_api.h。
 */
#pragma once

#include "esp_err.h"
#include <stdint.h>
#include "comm/espnow_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化 esp_now、注册接收回调、加入广播 peer。 */
esp_err_t espnow_link_init(void);

/** 接收任务（绑定 APP_CORE_BUSINESS）：回调入队 -> 本任务按帧类型分发。 */
void espnow_link_task(void *pvParameters);

/** 登记一个从机 MAC 为 peer；下发单播命令前必须先登记。 */
esp_err_t espnow_link_register_peer(const uint8_t mac[6]);

/** 移除一个 peer。 */
esp_err_t espnow_link_remove_peer(const uint8_t mac[6]);

/** 当前登记的在册从机数（供 UI 状态显示）。 */
uint8_t espnow_link_get_peer_count(void);

/** 主机 -> 从机下发命令；mac 传 NULL 表示广播。 */
esp_err_t espnow_link_send_cmd(const uint8_t mac[6], uint8_t cmd, int32_t arg);

#ifdef __cplusplus
}
#endif
