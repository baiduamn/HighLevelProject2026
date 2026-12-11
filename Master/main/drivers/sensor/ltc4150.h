/**
 * @file ltc4150.h
 * @brief LTC4150 库伦计驱动（INT 脉冲计数 + POL 方向判断）。
 *
 * INT 每个电荷单位输出一个低脉冲，POL 低=放电、高=充电。
 * 默认按 SparkFun 板 0.05Ω 采样电阻：1Ah = 5859 pulses。
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t  charge_mah;        /* 累计净电荷 (mAh)，正=净充电，负=净放电 */
    float    current_ma;        /* 由最近两次脉冲间隔估算的平均电流，正=充电 */
    uint32_t pulses_charge;     /* 充电方向脉冲数 */
    uint32_t pulses_discharge;  /* 放电方向脉冲数 */
} ltc4150_data_t;

/** 配置 INT/POL GPIO 并注册脉冲 ISR；须在任务创建前调用 */
esp_err_t ltc4150_init(void);

/** 读取累计电荷与估算电流 */
esp_err_t ltc4150_read(ltc4150_data_t *out_data);

/** 清零累计脉冲计数 */
esp_err_t ltc4150_reset(void);

/** 周期打印库伦计状态的 FreeRTOS 任务入口 */
void ltc4150_task(void *arg);

#ifdef __cplusplus
}
#endif
