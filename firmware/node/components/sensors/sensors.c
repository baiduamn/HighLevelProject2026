#include "sensors.h"

#include <string.h>

#include "esp_log.h"

#include "sensor_env.h"
#include "sensor_pm25.h"
#include "sensor_power.h"

static const char *TAG = "sensors";

esp_err_t sensors_init(sensor_role_t role)
{
    if (role == SENSOR_ROLE_ENV) {
        return sensor_env_init();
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
        esp_err_t err = sensor_env_read(&temp, &humi, &lux);
        if (err != ESP_OK) {
            return err;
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
        if (sensor_pm25_read(&pm) != ESP_OK) {
            return ESP_ERR_INVALID_STATE;
        }
        if (sensor_power_read(&pw) != ESP_OK) {
            return ESP_ERR_INVALID_STATE;
        }

        out->values[0] = (float)pm.pm25_ugm3;
        out->values[1] = (float)pw.charge_mah;
        out->values[2] = pw.current_ma;
        out->n_values  = 3;
        return ESP_OK;
    }

    return ESP_ERR_INVALID_ARG;
}
