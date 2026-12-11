/**
 * @file ui_Setting.h
 * @brief 设置页骨架：WiFi 输入框 + 三个动作按钮。
 */
#pragma once

#include "lvgl.h"

#ifdef __cplusplus
extern "C" {
#endif

extern lv_obj_t *ui_Setting;
extern lv_obj_t *ui_TextSsid;
extern lv_obj_t *ui_TextPass;
extern lv_obj_t *ui_BtnApply;
extern lv_obj_t *ui_BtnMail;
extern lv_obj_t *ui_BtnClearAlarm;
extern lv_obj_t *ui_LabelHint;

void ui_Setting_screen_init(void);
void ui_Setting_screen_destroy(void);
void ui_Setting_refresh(void);

#ifdef __cplusplus
}
#endif
