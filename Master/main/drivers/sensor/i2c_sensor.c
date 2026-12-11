/**
 * @file i2c_sensor.c
 * @brief AHT20 + VEML7700 驱动实现：共用 I2C0 总线，同一任务周期读取打印。
 */
#include "drivers/sensor/i2c_sensor.h"
#include "config/app_config.h"

#include "aht20.h"
#include "veml7700.h"
#include "i2c_bus.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "drivers/monitor/wdt_guard.h"

static const char *TAG = "i2c_sensor";

static i2c_bus_handle_t    s_i2c_bus = NULL;
static aht20_dev_handle_t  s_aht20   = NULL;
static veml7700_handle_t   s_veml    = NULL;

esp_err_t i2c_sensor_init(void)
{
    if (s_aht20 != NULL) {
        return ESP_OK;   /* 避免重复初始化 */
    }

    /* i2c_bus 在 IDF >= 5.3 默认基于新 i2c_master 驱动，与触摸用的 I2C_NUM_1 互不干扰 */
    i2c_config_t bus_conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = PIN_I2C0_SDA,
        .scl_io_num = PIN_I2C0_SCL,
        .sda_pullup_en = true,
        .scl_pullup_en = true,
        .master.clk_speed = AHT20_I2C_CLK_HZ,
    };

    s_i2c_bus = i2c_bus_create(AHT20_I2C_PORT, &bus_conf);
    if (s_i2c_bus == NULL) {
        ESP_LOGE(TAG, "i2c_bus_create failed (port=%d)", AHT20_I2C_PORT);
        return ESP_FAIL;
    }

    aht20_i2c_config_t sensor_conf = {
        .bus_inst = s_i2c_bus,
        .i2c_addr = AHT20_I2C_ADDR,
    };
    esp_err_t err = aht20_new_sensor(&sensor_conf, &s_aht20);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "aht20_new_sensor failed: %s", esp_err_to_name(err));
        i2c_bus_delete(&s_i2c_bus);
        return err;
    }

    ESP_LOGI(TAG, "AHT20 ready: I2C%d SDA=%d SCL=%d addr=0x%02X",
             AHT20_I2C_PORT, PIN_I2C0_SDA, PIN_I2C0_SCL, AHT20_I2C_ADDR);

    /* VEML7700 复用同一条 I2C0：从 i2c_bus 取出 IDF 原生 bus 句柄 */
    i2c_master_bus_handle_t master = i2c_bus_get_internal_bus_handle(s_i2c_bus);
    if (master == NULL) {
        ESP_LOGE(TAG, "i2c_bus_get_internal_bus_handle failed, VEML7700 skipped");
    } else {
        veml7700_config_t als_conf = I2C_VEML7700_CONFIG_DEFAULT;
        als_conf.irq_enabled = false;   /* 本工程未接 VEML7700 中断脚 */
        err = veml7700_init(master, &als_conf, &s_veml);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "veml7700_init failed: %s", esp_err_to_name(err));
            s_veml = NULL;
        } else {
            ESP_LOGI(TAG, "VEML7700 ready on same I2C%d bus, addr=0x%02X",
                     AHT20_I2C_PORT, I2C_VEML7700_DEV_ADDR);
        }
    }

    return ESP_OK;   /* VEML7700 缺失不阻断 AHT20 采集任务 */
}

esp_err_t i2c_sensor_read_aht20(i2c_sensor_data_t *out_data)
{
    if (out_data == NULL || s_aht20 == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    uint32_t temp_raw = 0, hum_raw = 0;
    esp_err_t err = aht20_read_temperature_humidity(s_aht20,
                                                    &temp_raw, &out_data->temperature,
                                                    &hum_raw, &out_data->humidity);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read failed: %s", esp_err_to_name(err));
    }
    return err;
}

esp_err_t i2c_sensor_read_veml7700(float *out_lux)
{
    if (out_lux == NULL || s_veml == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = veml7700_get_ambient_light(s_veml, out_lux);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "VEML7700 read failed: %s", esp_err_to_name(err));
    }
    return err;
}

void i2c_sensor_task(void *arg)
{
    (void)arg;
    wdt_guard_register();

    i2c_sensor_data_t data;
    while (1) {
        esp_err_t th_err  = i2c_sensor_read_aht20(&data);
        esp_err_t lux_err = i2c_sensor_read_veml7700(&data.ambient_lux);

        if (th_err == ESP_OK && lux_err == ESP_OK) {
            ESP_LOGI(TAG, "AHT20: %.2f degC, %.2f %%RH | VEML7700: %.2f lux",
                     data.temperature, data.humidity, data.ambient_lux);
        } else if (th_err == ESP_OK) {
            ESP_LOGI(TAG, "AHT20: %.2f degC, %.2f %%RH | VEML7700: N/A",
                     data.temperature, data.humidity);
        } else if (lux_err == ESP_OK) {
            ESP_LOGI(TAG, "AHT20: N/A | VEML7700: %.2f lux", data.ambient_lux);
        }

        wdt_guard_feed();
        vTaskDelay(pdMS_TO_TICKS(I2C_SENSOR_TASK_PERIOD_MS));
    }
}
