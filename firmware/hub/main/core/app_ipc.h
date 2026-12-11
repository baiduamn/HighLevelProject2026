/**
 * @file app_ipc.h
 * @brief 进程间通信 (IPC) 统一收口：FreeRTOS 队列与事件标志组。
 *
 * 所有模块仅通过本模块耦合，避免散落 extern 全局变量。
 */
#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "esp_err.h"
#include "comm/sensor_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- 事件标志位 ---- */
#define NET_BIT_CONNECTED   (1 << 0)  /* Wi-Fi 已连接且有 IP */
#define NET_BIT_MQTT_READY  (1 << 1)  /* MQTT broker 已连接   */
#define ALARM_BIT_ACTIVE    (1 << 2)  /* 存在超限告警          */

/* ---- 全局句柄（各模块只读使用，创建在 app_ipc_init 中完成） ---- */
extern QueueHandle_t      xQueue_RawData;  /* 元素 SensorData_t（值拷贝） */
extern QueueHandle_t      xQueue_MqttTx;   /* 元素 char*（JSON 指针）     */
extern EventGroupHandle_t xEventGroupNet;  /* 网络/告警状态位             */

/** 初始化全部队列与事件组。须在创建任何任务前调用。 */
esp_err_t app_ipc_init(void);

#ifdef __cplusplus
}
#endif