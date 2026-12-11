/**
 * @file alert.h
 * @brief 告警状态锁存（骨架：去掉了 LED 任务，只保留状态与接口）。
 *
 * 语义：触发后保持告警，必须 alert_clear() 手动解除。
 */
#pragma once

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t alert_init(void);
esp_err_t alert_raise(void);
esp_err_t alert_clear(void);
bool      alert_is_active(void);

#ifdef __cplusplus
}
#endif
