/**
 * @file i2c_sensor.h
 * @brief 环境传感器驱动封装：AHT20 温湿度 + VEML7700 环境光。
 *
 * 两者共用下行 I2C_NUM_0 总线，管脚统一取自 config/pinmap.h。
 * i2c_sensor_task() 在同一任务里周期读取并打印温湿度与照度，由 app_main 创建。
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 一次采样结果：摄氏度 / %RH / lux */
typedef struct {
    float temperature;
    float humidity;
    float ambient_lux;
} i2c_sensor_data_t;

/** 初始化 I2C0 总线、AHT20 与 VEML7700 句柄，须在任务创建前调用 */
esp_err_t i2c_sensor_init(void);

/** 读取 AHT20 温湿度，写入 out_data->temperature / humidity；out_data 不可为 NULL */
esp_err_t i2c_sensor_read_aht20(i2c_sensor_data_t *out_data);

/** 读取 VEML7700 环境光照度（lux），写入 out_lux；out_lux 不可为 NULL */
esp_err_t i2c_sensor_read_veml7700(float *out_lux);

/** 周期读取并打印温湿度 + 照度的 FreeRTOS 任务入口 */
void i2c_sensor_task(void *arg);

#ifdef __cplusplus
}
#endif
