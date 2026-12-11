/**
 * @file espnow_link.h
 * @brief 通用 ESP-NOW 链路层（从机侧为主，主机也可用于发送命令）。
 *
 * 只负责：初始化、收帧校验、按帧类型发送遥测/命令/ACK。
 * 帧格式唯一来源是 espnow_protocol.h。
 */
#pragma once

#include <stdint.h>

#include "esp_err.h"
#include "espnow_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 收到一帧校验通过的数据；回调运行在 Wi-Fi 任务，禁止阻塞 */
typedef void (*espnow_link_rx_cb_t)(const espnow_frame_t *frame, const uint8_t src_mac[6]);

/** 初始化 NVS / Wi-Fi(STA) / ESP-NOW，并加入广播 peer */
esp_err_t espnow_link_init(void);

/** 注册接收回调 */
esp_err_t espnow_link_set_rx_cb(espnow_link_rx_cb_t cb);

/** 发送遥测（广播） */
esp_err_t espnow_link_send_telemetry(uint8_t node_id, uint8_t role, uint16_t seq,
                                     const SensorData_t *data);

/** 发送命令；dst_mac 为 NULL 时广播 */
esp_err_t espnow_link_send_cmd(const uint8_t dst_mac[6], uint8_t cmd, int32_t arg);

/** 发送命令应答；dst_mac 为 NULL 时广播 */
esp_err_t espnow_link_send_ack(const uint8_t dst_mac[6], uint8_t cmd, int32_t status);

#ifdef __cplusplus
}
#endif
