#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化 AHT20 独占的 I2C 总线与器件 */
esp_err_t sensor_aht20_init(void);

/** 读温度(°C)与湿度(%RH) */
esp_err_t sensor_aht20_read(float *temperature_c, float *humidity_rh);

#ifdef __cplusplus
}
#endif
