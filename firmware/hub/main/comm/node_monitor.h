/**
 * @file node_monitor.h
 * @brief 从机在线状态监控：按 node_id 记录最后一次收到帧的时间。
 *
 * 从机每 2 秒上报一次遥测，超过 NODE_OFFLINE_TIMEOUT_US 没收到就判离线。
 * 状态变化通过串口打印，并通知 UI（UI_EV_PEER），后续 UI/MQTT 可直接读取。
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "espnow_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 超过这个时间没收到该节点任何帧，判为离线（当前 10 秒） */
#define NODE_OFFLINE_TIMEOUT_US  (10 * 1000 * 1000)

esp_err_t node_monitor_init(void);

/** 收到某节点的帧时调用（刷新最后在线时间，首次/重新上线会打日志） */
void node_monitor_touch(uint8_t node_id, uint8_t role, const uint8_t mac[6]);

/** 周期调用（建议 1 秒一次）：检测超时离线，并周期打印在线汇总 */
void node_monitor_tick(void);

/** 查询某节点当前是否在线 */
bool node_monitor_is_online(uint8_t node_id);

/** 在线的节点位图：bit0 对应 node 1，bit1 对应 node 2 ... */
uint8_t node_monitor_online_mask(void);

#ifdef __cplusplus
}
#endif
