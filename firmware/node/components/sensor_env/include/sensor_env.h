#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化 I2C 总线、AHT20 与 VEML7700 */
esp_err_t sensor_env_init(void);

/** 读温度(°C)、湿度(%RH)、照度(lux)；VEML7700 缺失时 lux 置 0 */
esp_err_t sensor_env_read(float *temperature_c, float *humidity_rh, float *lux);

#ifdef __cplusplus
}
#endif
