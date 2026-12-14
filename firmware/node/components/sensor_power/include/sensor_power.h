#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float    charge_mah;        /* 累计净电荷 mAh（小数），正=净充电 */
    float    current_ma;        /* 最近两次脉冲估算的电流 */
    uint32_t pulses_charge;
    uint32_t pulses_discharge;
} power_data_t;

/** 配置 INT/POL GPIO 并注册脉冲 ISR */
esp_err_t sensor_power_init(void);

/** 读取累计电荷与电流 */
esp_err_t sensor_power_read(power_data_t *out_data);

/** 清零累计脉冲 */
esp_err_t sensor_power_reset(void);

#ifdef __cplusplus
}
#endif
