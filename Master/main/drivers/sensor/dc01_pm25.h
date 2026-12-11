/**
 * @file dc01_pm25.h
 * @brief DC01/D01 红外 PM2.5 传感器驱动（UART，9600 8N1）。
 *
 * 传感器主动输出 4 字节帧：A5 | DATAH | DATAL | CHK
 * CHK = (0xA5 + DATAH + DATAL) ^ 0x80，浓度 = (DATAH << 7) | (DATAL & 0x7F)。
 * 只接传感器 TX -> ESP32 RX 即可。
 */
#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t pm25_ugm3;   /* 最近一次有效帧的 PM2.5 浓度 (ug/m3) */
    uint32_t frames;      /* 累计有效帧数 */
    uint32_t errors;      /* 累计校验失败帧数 */
} dc01_pm25_data_t;

/** 初始化 UART1；须在任务创建前调用 */
esp_err_t dc01_pm25_init(void);

/** 从 UART 缓冲区收取并解析所有可读字节（非阻塞） */
esp_err_t dc01_pm25_poll(void);

/** 读取最近一次有效采样；无有效帧时返回 ESP_ERR_INVALID_STATE */
esp_err_t dc01_pm25_read(dc01_pm25_data_t *out_data);

/** 周期解析并打印 PM2.5 的 FreeRTOS 任务入口 */
void dc01_pm25_task(void *arg);

#ifdef __cplusplus
}
#endif
