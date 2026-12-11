#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t pm25_ugm3;
    uint32_t frames;
    uint32_t errors;
} pm25_data_t;

/** 初始化 DC01 UART（9600 8N1） */
esp_err_t sensor_pm25_init(void);

/** 非阻塞收取并解析 UART 数据 */
esp_err_t sensor_pm25_poll(void);

/** 读取最近一次有效帧 */
esp_err_t sensor_pm25_read(pm25_data_t *out_data);

#ifdef __cplusplus
}
#endif
