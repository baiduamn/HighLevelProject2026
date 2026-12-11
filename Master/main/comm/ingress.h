/**
 * @file ingress.h
 * @brief 下行数据统一入口（Ingress）契约。
 *
 * 当前只保留 ESP-NOW 一条下行通道。任何通道收到帧后只调 ingress_push()，
 * 业务层 data_process 只面向 xQueue_RawData，不感知数据来自哪块板子。
 * TODO(T6): 试着新增第二条通道（如 UART），只改这里和通道文件。
 */
#pragma once

#include "esp_err.h"
#include "comm/sensor_data.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    INGRESS_SRC_ESP_NOW = 0,
    INGRESS_SRC_MAX,
} ingress_source_t;

/** 把一帧数据推入上行队列（值拷贝、非阻塞）。队列满返回 ESP_ERR_NO_MEM。 */
esp_err_t ingress_push(ingress_source_t source, const SensorData_t *snap);

#ifdef __cplusplus
}
#endif
