/**
 * @file app_config.h
 * @brief 全局配置中心：管脚、任务参数、网络凭据、阈值。
 *
 * 【接入前】把 WIFI_SSID / WIFI_PASS 改成实际网络，
 * 或者烧录后在设置页调用 ui_api_set_wifi()（会写入 NVS 并自动回连）。
 * MQTT / SMTP 同样可在设置页通过 ui_api_set_* 覆盖，重启仍生效。
 *
 * ESP-NOW 帧协议参数（信道、魔数、最大 peer 数）不在这里，
 * 统一定义在 main/comm/espnow_protocol.h，主从两端共用。
 */
#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "config/pinmap.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ================= 任务配置 ================= */
#define APP_CORE_NET       0   /* 网络侧：mqtt_comm_task */
#define APP_CORE_BUSINESS  1   /* 业务侧：espnow_link_task / data_process_task */

#define TASK_STACK_NET     8192
#define TASK_STACK_DATA    4096
#define TASK_STACK_RADIO   4096
#define TASK_STACK_ALERT   4096
#define TASK_STACK_SENSOR  4096   /* AHT20 + VEML7700 采集任务 */
#define TASK_STACK_PM25    4096   /* DC01 PM2.5 UART 采集任务 */
#define TASK_STACK_COULOMB 4096   /* LTC4150 库伦计上报任务 */

#define TASK_PRIO_WIFI     3
#define TASK_PRIO_MQTT     3
#define TASK_PRIO_RADIO    5
#define TASK_PRIO_DATA     4
#define TASK_PRIO_ALERT    2
#define TASK_PRIO_SENSOR   2      /* 温湿度 + 照度采集 */
#define TASK_PRIO_PM25     2      /* PM2.5 UART 采集 */
#define TASK_PRIO_COULOMB  2      /* 库伦计上报 */

/* ================= 显示屏 (CO5300 QSPI) ================= */
#define DISPLAY_ENABLE      1   /* 置 0 可 headless 编译，跳过屏驱初始化 */
#define DISPLAY_LCD_HOST    SPI2_HOST
#define DISPLAY_PIXEL_CLK   (40 * 1000 * 1000)
#define DISPLAY_H_RES       460
#define DISPLAY_V_RES       460
#define DISPLAY_X_GAP       10
#define DISPLAY_Y_GAP       0
#define DISPLAY_ROTATION    0

/* ================= 触摸 (CST820, 独立 I2C_NUM_1) ================= */
#define TOUCH_I2C_PORT      I2C_NUM_1
#define TOUCH_I2C_CLK_HZ    (400 * 1000)

/* ================= AHT20 温湿度 (独立下行 I2C_NUM_0) ================= */
#define AHT20_I2C_PORT      I2C_NUM_0
#define AHT20_I2C_ADDR      0x38      /* AHT20 CE/ADDR 引脚拉低时为 0x38，拉高为 0x39 */
#define AHT20_I2C_CLK_HZ    (100 * 1000)
#define I2C_SENSOR_TASK_PERIOD_MS 2000u  /* I2C0 传感器共用采集周期（AHT20 转换约 80ms） */

/* ================= DC01 红外 PM2.5 (UART1) ================= */
#define DC01_UART_PORT      UART_NUM_1
#define DC01_UART_BAUD      9600
#define DC01_UART_BUF_SIZE  256
#define DC01_TASK_PERIOD_MS 1000u

/* ================= LTC4150 库伦计 ================= */
/* SparkFun 板 0.05Ω 采样电阻：1Ah = 5859 个 INT 脉冲，单脉冲 0.1707mAh */
#define LTC4150_PULSES_PER_AH  5859.0f
#define LTC4150_TASK_PERIOD_MS 2000u

/* ================= 消息队列容量 ================= */
#define QUEUE_RAW_CAP   16   /* xQueue_RawData: 接收 -> 处理 */
#define QUEUE_MQTT_CAP  8    /* xQueue_MqttTx: 处理 -> 发送(仅存 char* 指针) */

/* ================= ESP-NOW 工程开关 ================= */
/* 1 = 没有真实从机时，espnow_link_task 每 1s 注入一条模拟遥测，
 *     让下游 data_process / UI 有数据可显示；接上从机后务必置 0。 */
#define ESPNOW_SELF_TEST   0

/* ================= 网络上行 (Wi-Fi / MQTT) ================= */
#define WIFI_SSID      "your_ssid"      /* TODO: 改成实际网络 */
#define WIFI_PASS      "your_password"
#define WIFI_MAX_RETRY 10
#define WIFI_NVS_NS    "wifi_creds"     /* WiFi 凭据持久化命名空间 */

#define MQTT_BROKER_URI "mqtt://120.25.223.167:1883"
#define MQTT_USER       ""
#define MQTT_PASS       ""
#define MQTT_TOPIC_PUB  "lab/gateway/data"
#define MQTT_TOPIC_SUB  "lab/gateway/cmd"
#define MQTT_QOS        1
#define MQTT_KEEPALIVE_S 30

/* ================= SMTP 邮件 ================= */
#define SMTP_SERVER   "smtp.example.com"   /* TODO: 改成实际 SMTP 服务器 */
#define SMTP_PORT     465
#define SMTP_USE_SSL  1
#define SMTP_USER     "sender@example.com"
#define SMTP_PASS     "authorization_code"
#define SMTP_FROM     "sender@example.com"
#define SMTP_TO       "receiver@example.com"
#define SMTP_MIN_SEND_INTERVAL_MS  (60 * 1000)

/* ================= 告警阈值（可由 ui_api_set_threshold 运行期修改） ================= */
#define ALARM_TH_TEMP_HI  35.0f
#define ALARM_TH_TEMP_LO  5.0f
#define ALARM_TH_VIB_AMP  10.0f

/* ================= 其它 ================= */
#define TASK_PERIOD_MS  1000u
#define APP_WDT_EN      1

#ifdef __cplusplus
}
#endif
