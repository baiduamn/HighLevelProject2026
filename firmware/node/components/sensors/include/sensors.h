/**
 * @file sensors.h
 * @brief 从机传感器统一接口：按角色初始化并产出一帧遥测。
 *
 * 角色：
 *   ENV   -> AHT20 温湿度 + VEML7700 光照
 *   POWER -> DC01 PM2.5 + LTC4150 电量
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "espnow_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SENSOR_ROLE_ENV   = NODE_ROLE_ENV,
    SENSOR_ROLE_POWER = NODE_ROLE_POWER,
} sensor_role_t;

/** 初始化当前角色需要的总线与器件 */
esp_err_t sensors_init(sensor_role_t role);

/**
 * @brief 读一次数据并填成统一的 SensorData_t
 *
 * values 约定见 espnow_protocol.h：
 *   ENV   : [0]=温度 [1]=湿度 [2]=照度
 *   POWER : [0]=PM2.5 [1]=净电荷 [2]=电流
 */
esp_err_t sensors_read(sensor_role_t role, SensorData_t *out);

#ifdef __cplusplus
}
#endif
