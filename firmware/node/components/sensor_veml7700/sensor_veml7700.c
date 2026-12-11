#include "sensor_veml7700.h"

#include "sdkconfig.h"

#include "esp_log.h"
#include "i2c_bus.h"
#include "veml7700.h"

static const char *TAG = "sensor_veml";

static i2c_bus_handle_t  s_i2c_bus = NULL;
static veml7700_handle_t s_veml    = NULL;

esp_err_t sensor_veml7700_init(void)
{
    if (s_veml != NULL) {
        return ESP_OK;
    }

    i2c_config_t bus_conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = CONFIG_SENSOR_VEML_SDA,
        .scl_io_num = CONFIG_SENSOR_VEML_SCL,
        .sda_pullup_en = true,
        .scl_pullup_en = true,
        .master.clk_speed = CONFIG_SENSOR_VEML_CLK_HZ,
    };

    s_i2c_bus = i2c_bus_create(CONFIG_SENSOR_VEML_I2C_PORT, &bus_conf);
    if (s_i2c_bus == NULL) {
        ESP_LOGE(TAG, "i2c_bus_create failed (port=%d)", CONFIG_SENSOR_VEML_I2C_PORT);
        return ESP_FAIL;
    }

    i2c_master_bus_handle_t master = i2c_bus_get_internal_bus_handle(s_i2c_bus);
    if (master == NULL) {
        ESP_LOGE(TAG, "i2c_bus_get_internal_bus_handle failed");
        i2c_bus_delete(&s_i2c_bus);
        return ESP_FAIL;
    }

    veml7700_config_t als_conf = I2C_VEML7700_CONFIG_DEFAULT;
    als_conf.irq_enabled = false;

    esp_err_t err = veml7700_init(master, &als_conf, &s_veml);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "veml7700_init failed: %s", esp_err_to_name(err));
        i2c_bus_delete(&s_i2c_bus);
        return err;
    }

    ESP_LOGI(TAG, "VEML7700 ready: I2C%d SDA=%d SCL=%d addr=0x%02X",
             CONFIG_SENSOR_VEML_I2C_PORT, CONFIG_SENSOR_VEML_SDA,
             CONFIG_SENSOR_VEML_SCL, I2C_VEML7700_DEV_ADDR);
    return ESP_OK;
}

esp_err_t sensor_veml7700_read(float *lux)
{
    if (lux == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (s_veml == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    float value = 0.0f;
    esp_err_t err = veml7700_get_ambient_light(s_veml, &value);
    if (err == ESP_OK) {
        *lux = value;
    } else {
        ESP_LOGW(TAG, "read failed: %s", esp_err_to_name(err));
    }
    return err;
}
