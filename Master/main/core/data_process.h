/**
 * @file data_process.h
 * @brief 核心业务：数据清洗、阈值告警、JSON 打包与断网续传调度（骨架空壳）。
 *
 * 骨架实现：消费 xQueue_RawData -> 缓存最新快照 -> 通知 UI
 *          -> 在线时 cJSON 打包进 xQueue_MqttTx；离线直接丢弃。
 * TODO(T7): 补上阈值判断与 alert_raise()/clear()。
 */
#pragma once

#include "esp_err.h"
#include "comm/sensor_data.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化处理任务所需资源。 */
esp_err_t data_process_init(void);

/** 数据处理任务。绑定 APP_CORE_BUSINESS。 */
void data_process_task(void *pvParameters);

/** 返回最近一帧传感器数据（供邮件正文/日志等外部读取）。
 *  @param out 输出最新帧
 *  @return ESP_OK 已拷贝到 out；ESP_ERR_NOT_FOUND 尚无数据。 */
esp_err_t data_process_get_latest(SensorData_t *out);

#ifdef __cplusplus
}
#endif