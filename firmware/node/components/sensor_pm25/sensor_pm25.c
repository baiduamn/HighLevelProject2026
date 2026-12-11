#include "sensor_pm25.h"

#include <stdbool.h>

#include "sdkconfig.h"

#include "driver/uart.h"
#include "esp_log.h"

static const char *TAG = "sensor_pm25";

static bool        s_ready = false;
static pm25_data_t s_data  = { 0 };

static uint8_t s_state  = 0;
static uint8_t s_data_h = 0;
static uint8_t s_data_l = 0;

static void parse_byte(uint8_t b)
{
    switch (s_state) {
    case 0:
        if (b == 0xA5) {
            s_state = 1;
        }
        break;
    case 1:
        s_data_h = b;
        s_state = 2;
        break;
    case 2:
        s_data_l = b;
        s_state = 3;
        break;
    case 3: {
        uint8_t expected = (uint8_t)(0xA5 + s_data_h + s_data_l);
        expected ^= 0x80;
        if (b == expected) {
            s_data.pm25_ugm3 = (uint16_t)(((uint16_t)s_data_h << 7) | (s_data_l & 0x7F));
            s_data.frames++;
        } else {
            s_data.errors++;
        }
        s_state = (b == 0xA5) ? 1 : 0;
        break;
    }
    default:
        s_state = 0;
        break;
    }
}

esp_err_t sensor_pm25_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    uart_config_t cfg = {
        .baud_rate = CONFIG_SENSOR_PM25_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_param_config(CONFIG_SENSOR_PM25_UART_PORT, &cfg);
    if (err != ESP_OK) {
        return err;
    }
    err = uart_set_pin(CONFIG_SENSOR_PM25_UART_PORT, CONFIG_SENSOR_PM25_TX,
                       CONFIG_SENSOR_PM25_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        return err;
    }
    err = uart_driver_install(CONFIG_SENSOR_PM25_UART_PORT, 256, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        return err;
    }

    uart_flush(CONFIG_SENSOR_PM25_UART_PORT);
    s_ready = true;
    ESP_LOGI(TAG, "DC01 ready: UART%d TX=%d RX=%d baud=%d",
             CONFIG_SENSOR_PM25_UART_PORT, CONFIG_SENSOR_PM25_TX,
             CONFIG_SENSOR_PM25_RX, CONFIG_SENSOR_PM25_BAUD);
    return ESP_OK;
}

esp_err_t sensor_pm25_poll(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t buf[64];
    int len = uart_read_bytes(CONFIG_SENSOR_PM25_UART_PORT, buf, sizeof(buf), 0);
    for (int i = 0; i < len; i++) {
        parse_byte(buf[i]);
    }
    return ESP_OK;
}

esp_err_t sensor_pm25_read(pm25_data_t *out_data)
{
    if (out_data == NULL || !s_ready || s_data.frames == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    *out_data = s_data;
    return ESP_OK;
}
