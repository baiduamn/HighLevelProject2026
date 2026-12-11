/**
 * @file display_lvgl.h
 * @brief 显示屏子系统：CO5300(QSPI) + CST820 触摸 + LVGL9(esp_lvgl_adapter)。
 *
 * 按官方 ESP Display Panel 体系移植：单一入口 init，封装 SPI 总线、panel、
 * 触摸、适配层与官方 demo 的创建。初始化失败返回错误码，不阻断网关其余功能。
 */
#pragma once

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化显示屏 + 触摸 + LVGL，并创建官方 widget demo UI。
 *  @return ESP_OK 成功；其余错误则屏幕不可用，调用方可选择继续无屏运行。 */
esp_err_t display_lvgl_init(void);

/** 开关屏幕显示（true=点亮, false=熄灭）。无屏/初始化失败时安全返回。
 *  @return ESP_OK 成功；ESP_ERR_INVALID_STATE 表示显示未初始化。 */
esp_err_t display_lvgl_set_power(bool on);

/** 查询当前屏幕是否点亮。 */
bool display_lvgl_power_state(void);

#ifdef __cplusplus
}
#endif