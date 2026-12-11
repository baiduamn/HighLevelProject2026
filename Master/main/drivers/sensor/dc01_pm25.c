/**
 * @file dc01_pm25.c
 * @brief DC01/D01 红外 PM2.5 驱动实现：UART 字节流状态机解析。
 */
#include "drivers/sensor/dc01_pm25.h"
#include "config/app_config.h"

#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "drivers/monitor/wdt_guard.h"

static const char *TAG = "dc01";

static bool             s_ready = false;
static dc01_pm25_data_t s_data  = {0};

/* 解析状态机：0=等帧头 1=DATAH 2=DATAL 3=CHK */
static uint8_t s_state = 0;
static uint8_t s_data_h = 0;
static uint8_t s_data_l = 0;

static void dc01_parse_byte(uint8_t b)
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
                ESP_LOGD(TAG, "checksum mismatch: got 0x%02X expected 0x%02X", b, expected);
            }
            /* 校验字节也可能是下一帧的 0xA5，直接尝试重同步 */
            s_state = (b == 0xA5) ? 1 : 0;
            break;
        }

        default:
            s_state = 0;
            break;
    }
}

esp_err_t dc01_pm25_init(void)
{
    if (s_ready) {
        return ESP_OK;
    }

    uart_config_t uart_cfg = {
        .baud_rate = DC01_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    esp_err_t err = uart_param_config(DC01_UART_PORT, &uart_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_param_config failed: %s", esp_err_to_name(err));
        return err;
    }
    err = uart_set_pin(DC01_UART_PORT, PIN_PM25_UART_TX, PIN_PM25_UART_RX,
                       UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_set_pin failed: %s", esp_err_to_name(err));
        return err;
    }
    err = uart_driver_install(DC01_UART_PORT, DC01_UART_BUF_SIZE, 0, 0, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart_driver_install failed: %s", esp_err_to_name(err));
        return err;
    }

    uart_flush(DC01_UART_PORT);
    s_ready = true;
    ESP_LOGI(TAG, "DC01 ready: UART%d TX=%d RX=%d baud=%d",
             DC01_UART_PORT, PIN_PM25_UART_TX, PIN_PM25_UART_RX, DC01_UART_BAUD);
    return ESP_OK;
}

esp_err_t dc01_pm25_poll(void)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }

    uint8_t buf[64];
    int len = uart_read_bytes(DC01_UART_PORT, buf, sizeof(buf), 0);
    if (len > 0) {
        for (int i = 0; i < len; i++) {
            dc01_parse_byte(buf[i]);
        }
    }
    return ESP_OK;
}

esp_err_t dc01_pm25_read(dc01_pm25_data_t *out_data)
{
    if (out_data == NULL || !s_ready || s_data.frames == 0) {
        return ESP_ERR_INVALID_STATE;
    }
    *out_data = s_data;
    return ESP_OK;
}

void dc01_pm25_task(void *arg)
{
    (void)arg;
    wdt_guard_register();

    dc01_pm25_data_t data;
    while (1) {
        dc01_pm25_poll();
        if (dc01_pm25_read(&data) == ESP_OK) {
            ESP_LOGI(TAG, "PM2.5: %u ug/m3 (frames=%lu, errors=%lu)",
                     data.pm25_ugm3, (unsigned long)data.frames,
                     (unsigned long)data.errors);
        }
        wdt_guard_feed();
        vTaskDelay(pdMS_TO_TICKS(DC01_TASK_PERIOD_MS));
    }
}
