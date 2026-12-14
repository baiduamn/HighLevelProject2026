#include "sensor_power.h"

#include "sdkconfig.h"

#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "sensor_power";

/* 电流按 10 秒窗口的脉冲数求平均，避免单脉冲间隔估算在小电流下失真 */
#define LTC_CURRENT_WINDOW_US  (10LL * 1000 * 1000)

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static volatile uint32_t s_pulse_charge    = 0;
static volatile uint32_t s_pulse_discharge = 0;
static bool              s_ready           = false;

static bool    s_win_started     = false;
static int64_t s_win_start_us    = 0;
static int64_t s_win_start_net   = 0;
static float   s_last_current_ma = 0.0f;

static void IRAM_ATTR ltc_isr(void *arg)
{
    (void)arg;

    /* 先读 POL：CLR 会把 POL 解锁回实时状态，必须在清中断之前采样 */
    bool charging = (gpio_get_level(CONFIG_SENSOR_LTC_POL) != 0);

    portENTER_CRITICAL_ISR(&s_mux);
    if (charging) {
        s_pulse_charge++;
    } else {
        s_pulse_discharge++;
    }
    portEXIT_CRITICAL_ISR(&s_mux);

#if CONFIG_SENSOR_LTC_CLR_GPIO >= 0
    /* INT 是锁存输出：拉低 CLR >= 20us 才能让 INT 回高，否则不会再有下一个下降沿 */
    gpio_set_level(CONFIG_SENSOR_LTC_CLR_GPIO, 0);
    esp_rom_delay_us(25);
    gpio_set_level(CONFIG_SENSOR_LTC_CLR_GPIO, 1);
#endif
}

esp_err_t sensor_power_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    gpio_config_t int_cfg = {
        .pin_bit_mask = (1ULL << CONFIG_SENSOR_LTC_INT),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    esp_err_t err = gpio_config(&int_cfg);
    if (err != ESP_OK) {
        return err;
    }

    gpio_config_t pol_cfg = {
        .pin_bit_mask = (1ULL << CONFIG_SENSOR_LTC_POL),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&pol_cfg);
    if (err != ESP_OK) {
        return err;
    }

#if CONFIG_SENSOR_LTC_CLR_GPIO >= 0
    gpio_config_t clr_cfg = {
        .pin_bit_mask = (1ULL << CONFIG_SENSOR_LTC_CLR_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    err = gpio_config(&clr_cfg);
    if (err != ESP_OK) {
        return err;
    }
    gpio_set_level(CONFIG_SENSOR_LTC_CLR_GPIO, 1); /* 空闲高电平 */
#endif

    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    err = gpio_isr_handler_add(CONFIG_SENSOR_LTC_INT, ltc_isr, NULL);
    if (err != ESP_OK) {
        return err;
    }

    s_ready = true;
#if CONFIG_SENSOR_LTC_CLR_GPIO >= 0
    ESP_LOGI(TAG, "LTC4150 ready: INT=%d POL=%d CLR=%d, %d pulses/Ah",
             CONFIG_SENSOR_LTC_INT, CONFIG_SENSOR_LTC_POL,
             CONFIG_SENSOR_LTC_CLR_GPIO, CONFIG_SENSOR_LTC_PULSES_PER_AH);
#else
    ESP_LOGI(TAG, "LTC4150 ready: INT=%d POL=%d CLR=hardware, %d pulses/Ah",
             CONFIG_SENSOR_LTC_INT, CONFIG_SENSOR_LTC_POL,
             CONFIG_SENSOR_LTC_PULSES_PER_AH);
#endif
    return ESP_OK;
}

esp_err_t sensor_power_read(power_data_t *out_data)
{
    if (out_data == NULL || !s_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    uint32_t charge, discharge;

    portENTER_CRITICAL(&s_mux);
    charge = s_pulse_charge;
    discharge = s_pulse_discharge;
    portEXIT_CRITICAL(&s_mux);

    int64_t net = (int64_t)charge - (int64_t)discharge;
    out_data->charge_mah = (float)net * (1000.0f / CONFIG_SENSOR_LTC_PULSES_PER_AH);
    out_data->pulses_charge = charge;
    out_data->pulses_discharge = discharge;

    int64_t now = esp_timer_get_time();
    if (!s_win_started) {
        s_win_started = true;
        s_win_start_us = now;
        s_win_start_net = net;
    }

    int64_t dt_us = now - s_win_start_us;
    if (dt_us >= LTC_CURRENT_WINDOW_US) {
        int64_t dnet = net - s_win_start_net;
        float d_mah = (float)dnet * (1000.0f / CONFIG_SENSOR_LTC_PULSES_PER_AH);
        float hours = (float)dt_us / 3600000000.0f;
        s_last_current_ma = d_mah / hours;
        s_win_start_us = now;
        s_win_start_net = net;
    }

    out_data->current_ma = s_last_current_ma;
    return ESP_OK;
}

esp_err_t sensor_power_reset(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    portENTER_CRITICAL(&s_mux);
    s_pulse_charge = 0;
    s_pulse_discharge = 0;
    portEXIT_CRITICAL(&s_mux);
    s_win_started = false;
    s_win_start_net = 0;
    s_last_current_ma = 0.0f;
    return ESP_OK;
}
