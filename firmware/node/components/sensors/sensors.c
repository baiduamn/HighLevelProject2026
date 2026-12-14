#include "sensors.h"

#include <string.h>

#include "sdkconfig.h"

#include "esp_log.h"

#include "sensor_aht20.h"
#include "sensor_pm25.h"
#include "sensor_power.h"
#include "sensor_veml7700.h"

/* AHT20 和 VEML7700 各走一路 I2C，端口不能相同 */
#if CONFIG_SENSOR_AHT20_I2C_PORT == CONFIG_SENSOR_VEML_I2C_PORT
#error "AHT20 and VEML7700 must use different I2C ports"
#endif

static const char *TAG = "sensors";

esp_err_t sensors_init(sensor_role_t role)
{
    if (role == SENSOR_ROLE_ENV) {
        esp_err_t err = sensor_aht20_init();
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "AHT20 init failed: %s", esp_err_to_name(err));
            return err;
        }
        err = sensor_veml7700_init();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "VEML7700 init failed (%s), lux will be 0",
                     esp_err_to_name(err));
        }
        return ESP_OK;
    }

    if (role == SENSOR_ROLE_POWER) {
        esp_err_t e1 = sensor_pm25_init();
        esp_err_t e2 = sensor_power_init();
        if (e1 != ESP_OK || e2 != ESP_OK) {
            ESP_LOGE(TAG, "power sensors init failed: pm25=%s ltc=%s",
                     esp_err_to_name(e1), esp_err_to_name(e2));
            return ESP_FAIL;
        }
        return ESP_OK;
    }

    ESP_LOGE(TAG, "unknown role %d", (int)role);
    return ESP_ERR_INVALID_ARG;
}

esp_err_t sensors_read(sensor_role_t role, SensorData_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(out, 0, sizeof(*out));
    out->type = (sensor_type_t)role;

    if (role == SENSOR_ROLE_ENV) {
        float temp = 0.0f, humi = 0.0f, lux = 0.0f;
        esp_err_t aht_err = sensor_aht20_read(&temp, &humi);
        esp_err_t lux_err = sensor_veml7700_read(&lux);

        if (aht_err != ESP_OK && lux_err != ESP_OK) {
            return ESP_FAIL;
        }

        out->values[0] = temp;
        out->values[1] = humi;
        out->values[2] = lux;
        out->n_values  = 3;
        return ESP_OK;
    }

    if (role == SENSOR_ROLE_POWER) {
        pm25_data_t pm;
        power_data_t pw;

        sensor_pm25_poll();

        /* PM2.5 未接 / 还没出帧时不阻断整帧上报，pm25 填 0；
         * LTC4150 初始化成功后始终可读（无脉冲时电量/电流为 0）。 */
        bool has_pm25 = (sensor_pm25_read(&pm) == ESP_OK);
        if (!has_pm25) {
            memset(&pm, 0, sizeof(pm));
        }
        if (sensor_power_read(&pw) != ESP_OK) {
            return ESP_ERR_INVALID_STATE;
        }

        out->values[0] = (float)pm.pm25_ugm3;
        out->values[1] = pw.charge_mah;
        out->values[2] = pw.current_ma;
        out->n_values  = 3;
        return ESP_OK;
    }

    return ESP_ERR_INVALID_ARG;
}
