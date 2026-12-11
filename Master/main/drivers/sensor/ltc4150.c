/**
 * @file ltc4150.c
 * @brief LTC4150 实现：GPIO 下降沿中断累计充放电脉冲，周期换算 mAh / mA。
 */
#include "drivers/sensor/ltc4150.h"
#include "config/app_config.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "drivers/monitor/wdt_guard.h"

static const char *TAG = "ltc4150";

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static volatile uint32_t s_pulse_charge    = 0;
static volatile uint32_t s_pulse_discharge = 0;
static volatile bool     s_last_charging   = true;
static volatile int64_t  s_last_pulse_us   = 0;   /* 0 表示尚未收到脉冲 */
static bool              s_ready           = false;

static void IRAM_ATTR ltc4150_int_isr(void *arg)
{
    (void)arg;
    bool charging = (gpio_get_level(PIN_LTC_POL) != 0);   /* POL 低 = 放电 */

    portENTER_CRITICAL_ISR(&s_mux);
    if (charging) {
        s_pulse_charge++;
    } else {
        s_pulse_discharge++;
    }
    s_last_charging = charging;
    s_last_pulse_us = esp_timer_get_time();
    portEXIT_CRITICAL_ISR(&s_mux);
}

esp_err_t ltc4150_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    gpio_config_t int_cfg = {
        .pin_bit_mask = (1ULL << PIN_LTC_INT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    esp_err_t err = gpio_config(&int_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config(INT) failed: %s", esp_err_to_name(err));
        return err;
    }

    gpio_config_t pol_cfg = {
        .pin_bit_mask = (1ULL << PIN_LTC_POL),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&pol_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_config(POL) failed: %s", esp_err_to_name(err));
        return err;
    }

    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "gpio_install_isr_service failed: %s", esp_err_to_name(err));
        return err;
    }

    err = gpio_isr_handler_add(PIN_LTC_INT, ltc4150_int_isr, NULL);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "gpio_isr_handler_add failed: %s", esp_err_to_name(err));
        return err;
    }

    s_ready = true;
    ESP_LOGI(TAG, "LTC4150 ready: INT=%d POL=%d, %.0f pulses/Ah",
             PIN_LTC_INT, PIN_LTC_POL, LTC4150_PULSES_PER_AH);
    return ESP_OK;
}

esp_err_t ltc4150_read(ltc4150_data_t *out_data)
{
    if (out_data == NULL || !s_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    uint32_t charge, discharge;
    bool last_charging;
    int64_t last_us;

    portENTER_CRITICAL(&s_mux);
    charge = s_pulse_charge;
    discharge = s_pulse_discharge;
    last_charging = s_last_charging;
    last_us = s_last_pulse_us;
    portEXIT_CRITICAL(&s_mux);

    int64_t net = (int64_t)charge - (int64_t)discharge;
    out_data->charge_mah = (int32_t)(net * (1000.0f / LTC4150_PULSES_PER_AH));
    out_data->pulses_charge = charge;
    out_data->pulses_discharge = discharge;

    /* I(mA) = 3600000 / (pulses_per_Ah * dt_sec) */
    int64_t now = esp_timer_get_time();
    int64_t dt = now - last_us;
    if (last_us > 0 && dt > 0 && dt < 5000000) {
        float ma = 3600000.0f / (LTC4150_PULSES_PER_AH * ((float)dt / 1000000.0f));
        out_data->current_ma = last_charging ? ma : -ma;
    } else {
        out_data->current_ma = 0.0f;   /* 超过 5s 无脉冲，视为静止 */
    }

    return ESP_OK;
}

esp_err_t ltc4150_reset(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&s_mux);
    s_pulse_charge = 0;
    s_pulse_discharge = 0;
    s_last_pulse_us = 0;
    portEXIT_CRITICAL(&s_mux);
    return ESP_OK;
}

void ltc4150_task(void *arg)
{
    (void)arg;
    wdt_guard_register();

    ltc4150_data_t data;
    while (1) {
        if (ltc4150_read(&data) == ESP_OK) {
            ESP_LOGI(TAG, "charge: %ld mAh, current: %.1f mA, pulses +%lu/-%lu",
                     (long)data.charge_mah, data.current_ma,
                     (unsigned long)data.pulses_charge,
                     (unsigned long)data.pulses_discharge);
        }
        wdt_guard_feed();
        vTaskDelay(pdMS_TO_TICKS(LTC4150_TASK_PERIOD_MS));
    }
}
