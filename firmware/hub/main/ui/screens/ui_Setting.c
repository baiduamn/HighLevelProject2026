/**
 * @file ui_Setting.c
 * @brief 设置页骨架：演示「UI -> ui_api setter」的完整写法。
 *
 * TODO(T12): 补上 MQTT URI / SMTP 凭据 / 告警阈值 / 从机命令的设置控件，
 *                   照 ui_event_BtnApply 的写法调 ui_api_set_* 即可。
 */
#include "ui.h"
#include "core/api/ui_api.h"

lv_obj_t *ui_Setting        = NULL;
lv_obj_t *ui_TextSsid       = NULL;
lv_obj_t *ui_TextPass       = NULL;
lv_obj_t *ui_BtnApply       = NULL;
lv_obj_t *ui_BtnMail        = NULL;
lv_obj_t *ui_BtnClearAlarm  = NULL;
lv_obj_t *ui_LabelHint      = NULL;

void ui_event_BtnApply(lv_event_t *e)
{
    (void)e;
    const char *ssid = lv_textarea_get_text(ui_TextSsid);
    const char *pass = lv_textarea_get_text(ui_TextPass);
    esp_err_t ret = ui_api_set_wifi(ssid, pass);
    lv_label_set_text_fmt(ui_LabelHint, "WiFi apply: %s",
                          ret == ESP_OK ? "OK" : esp_err_to_name(ret));
}

void ui_event_BtnMail(lv_event_t *e)
{
    (void)e;
    esp_err_t ret = ui_api_send_mail("ESP32 skeleton", NULL);
    lv_label_set_text_fmt(ui_LabelHint, "Send mail: %s",
                          ret == ESP_OK ? "OK" : esp_err_to_name(ret));
}

void ui_event_BtnClearAlarm(lv_event_t *e)
{
    (void)e;
    ui_api_clear_alarm();
    lv_label_set_text(ui_LabelHint, "Alarm cleared");
}

void ui_Setting_screen_init(void)
{
    ui_Setting = lv_obj_create(NULL);
    lv_obj_remove_flag(ui_Setting, LV_OBJ_FLAG_SCROLLABLE);

    ui_TextSsid = lv_textarea_create(ui_Setting);
    lv_textarea_set_one_line(ui_TextSsid, true);
    lv_textarea_set_placeholder_text(ui_TextSsid, "WiFi SSID");
    lv_obj_set_width(ui_TextSsid, 300);
    lv_obj_align(ui_TextSsid, LV_ALIGN_TOP_MID, 0, 20);

    ui_TextPass = lv_textarea_create(ui_Setting);
    lv_textarea_set_one_line(ui_TextPass, true);
    lv_textarea_set_text(ui_TextPass, "");
    lv_textarea_set_placeholder_text(ui_TextPass, "WiFi password");
    lv_obj_set_width(ui_TextPass, 300);
    lv_obj_align(ui_TextPass, LV_ALIGN_TOP_MID, 0, 80);

    ui_BtnApply = lv_button_create(ui_Setting);
    lv_obj_align(ui_BtnApply, LV_ALIGN_TOP_MID, 0, 145);
    lv_obj_t *lbl = lv_label_create(ui_BtnApply);
    lv_label_set_text(lbl, "Apply WiFi");
    lv_obj_add_event_cb(ui_BtnApply, ui_event_BtnApply, LV_EVENT_CLICKED, NULL);

    ui_BtnMail = lv_button_create(ui_Setting);
    lv_obj_align(ui_BtnMail, LV_ALIGN_TOP_MID, 0, 205);
    lbl = lv_label_create(ui_BtnMail);
    lv_label_set_text(lbl, "Send mail");
    lv_obj_add_event_cb(ui_BtnMail, ui_event_BtnMail, LV_EVENT_CLICKED, NULL);

    ui_BtnClearAlarm = lv_button_create(ui_Setting);
    lv_obj_align(ui_BtnClearAlarm, LV_ALIGN_TOP_MID, 0, 265);
    lbl = lv_label_create(ui_BtnClearAlarm);
    lv_label_set_text(lbl, "Clear alarm");
    lv_obj_add_event_cb(ui_BtnClearAlarm, ui_event_BtnClearAlarm, LV_EVENT_CLICKED, NULL);

    ui_LabelHint = lv_label_create(ui_Setting);
    lv_label_set_text(ui_LabelHint, "hint");
    lv_obj_align(ui_LabelHint, LV_ALIGN_TOP_MID, 0, 330);

    /* TODO(T13): 加返回 Home 的按钮 */
}

void ui_Setting_refresh(void)
{
    float t_hi = 0, v_amp = 0;
    ui_api_get_threshold(&t_hi, &v_amp);
    /* 占位：需要时在这里刷新阈值显示 */
    (void)t_hi;
    (void)v_amp;
}

void ui_Setting_screen_destroy(void)
{
    if (ui_Setting) lv_obj_del(ui_Setting);
    ui_Setting       = NULL;
    ui_TextSsid      = NULL;
    ui_TextPass      = NULL;
    ui_BtnApply      = NULL;
    ui_BtnMail       = NULL;
    ui_BtnClearAlarm = NULL;
    ui_LabelHint     = NULL;
}
