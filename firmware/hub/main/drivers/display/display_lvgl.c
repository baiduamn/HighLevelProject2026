/**
 * @file display_lvgl.c
 * @brief 显示屏子系统实现（CO5300 QSPI + CST820 + LVGL9 适配层 + 官方 demo）。
 *
 * 参考官方 esp-lvgl-adapter 示例流程，抽离为可初始化失败但不阻断整机的模块。
 */
#include "drivers/display/display_lvgl.h"
#include "drivers/display/co5300_init_cmds.h"
#include "config/app_config.h"

#include "esp_log.h"
#include "esp_timer.h"
#include "esp_check.h"

#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_touch_cst820.h"

#include "driver/spi_master.h"
#include "driver/i2c_master.h"

#include "esp_lv_adapter.h"
#include "ui.h"   /* SquareLine Studio 生成的自定义网关 UI */
#include "lvgl.h"
static const char *TAG = "display";

/* 面板句柄与屏幕状态（供 display_lvgl_set_power 使用） */
static esp_lcd_panel_handle_t s_panel = NULL;
static bool s_power = true;

/* ------------------------- 区域对齐回调 ------------------------- */
/* CO5300 要求刷屏区域按 2M 对齐，回调把起点向下取偶、终点向上取奇。 */
static void co5300_area_rounder_cb(lv_area_t *area, void *user_data)
{
    (void)user_data;
    area->x1 = (area->x1 >> 1) << 1;
    area->y1 = (area->y1 >> 1) << 1;
    area->x2 = ((area->x2 >> 1) << 1) + 1;
    area->y2 = ((area->y2 >> 1) << 1) + 1;
}

esp_err_t display_lvgl_init(void)
{
    ESP_LOGI(TAG, "init start (CO5300 QSPI 460x460 + CST820 + LVGL9)");

    /* ---- 1. SPI/QSPI 总线 ---- */
    spi_bus_config_t bus_cfg = CO5300_PANEL_BUS_QSPI_CONFIG(
        PIN_LCD_SCK, PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3,
        DISPLAY_H_RES * 80 * sizeof(uint16_t));
    if (spi_bus_initialize(DISPLAY_LCD_HOST, &bus_cfg, SPI_DMA_CH_AUTO) != ESP_OK) {
        ESP_LOGE(TAG, "spi_bus_initialize failed");
        return ESP_FAIL;
    }

    /* ---- 2. Panel IO (QSPI) ---- */
    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = PIN_LCD_CS,
        .dc_gpio_num = -1,
        .spi_mode = 0,
        .pclk_hz = DISPLAY_PIXEL_CLK,
        .trans_queue_depth = 1,
        .lcd_cmd_bits = 32,
        .lcd_param_bits = 8,
        .flags = { .quad_mode = true },
    };
    esp_lcd_panel_io_handle_t panel_io = NULL;
    if (esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)DISPLAY_LCD_HOST,
                                 &io_cfg, &panel_io) != ESP_OK) {
        ESP_LOGE(TAG, "new panel io failed");
        return ESP_FAIL;
    }

    /* ---- 3. CO5300 Panel ---- */
    co5300_vendor_config_t vendor_cfg = {
        .init_cmds = lcd_init_cmds,
        .init_cmds_size = lcd_init_cmds_size,
        .flags = { .use_qspi_interface = 1 },
    };
    esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = PIN_LCD_RST,
        .rgb_endian = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor_cfg,
    };
    esp_lcd_panel_handle_t panel = NULL;
    if (esp_lcd_new_panel_co5300(panel_io, &panel_cfg, &panel) != ESP_OK) {
        ESP_LOGE(TAG, "new panel co5300 failed");
        return ESP_FAIL;
    }
    s_panel = panel;   /* 供后续开关屏幕使用 */
    ESP_RETURN_ON_FALSE(esp_lcd_panel_reset(panel) == ESP_OK, ESP_FAIL, TAG, "panel reset failed");
    ESP_RETURN_ON_FALSE(esp_lcd_panel_init(panel) == ESP_OK, ESP_FAIL, TAG, "panel init failed");
    esp_lcd_panel_set_gap(panel, DISPLAY_X_GAP, DISPLAY_Y_GAP);
    ESP_RETURN_ON_FALSE(esp_lcd_panel_disp_on_off(panel, true) == ESP_OK, ESP_FAIL, TAG, "disp on failed");
    if (esp_lcd_panel_co5300_set_brightness(panel, 80) != ESP_OK) {
        ESP_LOGW(TAG, "set brightness failed (ignore)");
    }
    ESP_LOGI(TAG, "CO5300 QSPI 显示初始化完成 (%dx%d)", DISPLAY_H_RES, DISPLAY_V_RES);

    /* ---- 4. CST820 触摸 (独立 I2C_NUM_1) ---- */
    i2c_master_bus_config_t i2c_cfg = {
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .i2c_port = TOUCH_I2C_PORT,
        .scl_io_num = PIN_TOUCH_SCL,
        .sda_io_num = PIN_TOUCH_SDA,
        .flags.enable_internal_pullup = true,
    };
    i2c_master_bus_handle_t i2c_bus = NULL;
    if (i2c_new_master_bus(&i2c_cfg, &i2c_bus) != ESP_OK) {
        ESP_LOGE(TAG, "touch i2c bus init failed");
        return ESP_FAIL;
    }

    esp_lcd_panel_io_i2c_config_t tp_io_cfg = ESP_LCD_TOUCH_IO_I2C_CST820_CONFIG();
    tp_io_cfg.scl_speed_hz = TOUCH_I2C_CLK_HZ;
    esp_lcd_panel_io_handle_t tp_io = NULL;
    if (esp_lcd_new_panel_io_i2c(i2c_bus, &tp_io_cfg, &tp_io) != ESP_OK) {
        ESP_LOGE(TAG, "touch panel io failed");
        return ESP_FAIL;
    }

    esp_lcd_touch_config_t tp_cfg = {
        .x_max = DISPLAY_H_RES,
        .y_max = DISPLAY_V_RES,
        .rst_gpio_num = PIN_TOUCH_RST,
        .int_gpio_num = PIN_TOUCH_INT,
        .levels = { .reset = 0, .interrupt = 0 },
        .flags = { .swap_xy = 0, .mirror_x = 0, .mirror_y = 0 },
    };
    esp_lcd_touch_handle_t touch = NULL;
    if (esp_lcd_touch_new_i2c_cst820(tp_io, &tp_cfg, &touch) != ESP_OK) {
        ESP_LOGE(TAG, "touch cst820 init failed");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "CST820 触控初始化完成");

    /* ---- 5. esp_lvgl_adapter ---- */
    esp_lv_adapter_config_t adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG();
    adapter_cfg.stack_in_psram = true;
    if (esp_lv_adapter_init(&adapter_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "lv adapter init failed");
        return ESP_FAIL;
    }

    esp_lv_adapter_display_config_t disp_cfg =
        ESP_LV_ADAPTER_DISPLAY_SPI_WITH_PSRAM_DEFAULT_CONFIG(
            panel, panel_io, DISPLAY_H_RES, DISPLAY_V_RES, DISPLAY_ROTATION);
    lv_display_t *disp = esp_lv_adapter_register_display(&disp_cfg);
    if (disp == NULL) {
        ESP_LOGE(TAG, "register display failed");
        return ESP_FAIL;
    }

    /* 背景黑色全屏 */
    lv_obj_t *scr = lv_disp_get_scr_act(disp);
    if (scr) {
        lv_obj_remove_style_all(scr);
        lv_obj_set_style_bg_color(scr, lv_color_black(), LV_STATE_DEFAULT);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_STATE_DEFAULT);
        lv_obj_set_size(scr, LV_PCT(100), LV_PCT(100));
    }

    if (esp_lv_adapter_set_area_rounder_cb(disp, co5300_area_rounder_cb, NULL) != ESP_OK) {
        ESP_LOGW(TAG, "set area rounder cb failed (ignore)");
    }

    esp_lv_adapter_touch_config_t touch_cfg = ESP_LV_ADAPTER_TOUCH_DEFAULT_CONFIG(disp, touch);
    lv_indev_t *indev = esp_lv_adapter_register_touch(&touch_cfg);
    if (indev == NULL) {
        ESP_LOGW(TAG, "register touch failed (continue)");
    }

    if (esp_lv_adapter_start() != ESP_OK) {
        ESP_LOGE(TAG, "lv adapter start failed");
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "esp_lvgl_adapter 启动成功");

    /* ---- 6. 创建官方 demo UI（须在锁内） ---- */
    if (esp_lv_adapter_lock(portMAX_DELAY) != ESP_OK) {
        ESP_LOGE(TAG, "adapter lock failed");
        return ESP_FAIL;
    }
    ui_init();   /* 网关自定义 UI（Home + Setting），替代官方 demo */
    esp_lv_adapter_unlock();

    ESP_LOGI(TAG, "LVGL UI 创建完成");
    return ESP_OK;
}

esp_err_t display_lvgl_set_power(bool on)
{
    if (s_panel == NULL) {
        ESP_LOGW(TAG, "set_power(%d) ignored: display not initialized", on);
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t ret = esp_lcd_panel_disp_on_off(s_panel, on);
    if (ret == ESP_OK) {
        s_power = on;
        ESP_LOGI(TAG, "screen %s", on ? "ON" : "OFF");
    }
    return ret;
}

bool display_lvgl_power_state(void)
{
    return s_power;
}