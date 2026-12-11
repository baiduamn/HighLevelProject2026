#include "sensor_aht20.h"

#include "sdkconfig.h"

#include "aht20.h"
#include "esp_log.h"
#include "i2c_bus.h"

static const char *TAG = "sensor_aht20";

static i2c_bus_handle_t   s_i2c_bus = NULL;
static aht20_dev_handle_t s_aht20   = NULL;

esp_err_t sensor_aht20_init(void)
{
    if (s_aht20 != NULL) {
        return ESP_OK;
    }

    i2c_config_t bus_conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = CONFIG_SENSOR_AHT20_SDA,
        .scl_io_num = CONFIG_SENSOR_AHT20_SCL,
        .sda_pullup_en = true,
        .scl_pullup_en = true,
        .master.clk_speed = CONFIG_SENSOR_AHT20_CLK_HZ,
    };

    s_i2c_bus = i2c_bus_create(CONFIG_SENSOR_AHT20_I2C_PORT, &bus_conf);
    if (s_i2c_bus == NULL) {
        ESP_LOGE(TAG, "i2c_bus_create failed (port=%d)", CONFIG_SENSOR_AHT20_I2C_PORT);
        return ESP_FAIL;
    }

    aht20_i2c_config_t sensor_conf = {
        .bus_inst = s_i2c_bus,
        .i2c_addr = CONFIG_SENSOR_AHT20_ADDR,
    };
    esp_err_t err = aht20_new_sensor(&sensor_conf, &s_aht20);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "aht20_new_sensor failed: %s", esp_err_to_name(err));
        i2c_bus_delete(&s_i2c_bus);
        return err;
    }

    ESP_LOGI(TAG, "AHT20 ready: I2C%d SDA=%d SCL=%d addr=0x%02X",
             CONFIG_SENSOR_AHT20_I2C_PORT, CONFIG_SENSOR_AHT20_SDA,
             CONFIG_SENSOR_AHT20_SCL, CONFIG_SENSOR_AHT20_ADDR);
    return ESP_OK;
}

esp_err_t sensor_aht20_read(float *temperature_c, float *humidity_rh)
{
    if (temperature_c == NULL || humidity_rh == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_aht20 == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    uint32_t temp_raw = 0, hum_raw = 0;
    esp_err_t err = aht20_read_temperature_humidity(s_aht20, &temp_raw, temperature_c,
                                                    &hum_raw, humidity_rh);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "read failed: %s", esp_err_to_name(err));
    }
    return err;
}
