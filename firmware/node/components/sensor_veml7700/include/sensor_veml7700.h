#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化 VEML7700 独占的 I2C 总线与器件 */
esp_err_t sensor_veml7700_init(void);

/** 读环境光照度（lux） */
esp_err_t sensor_veml7700_read(float *lux);

#ifdef __cplusplus
}
#endif
