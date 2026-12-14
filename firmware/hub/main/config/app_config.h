/**
 * @file app_config.h
 * @brief 全局配置中心：管脚、任务参数、网络凭据、阈值。
 *
 * 【接入前】把 WIFI_SSID / WIFI_PASS 改成实际网络，
 * 或者烧录后在设置页调用 ui_api_set_wifi()（会写入 NVS 并自动回连）。
 * MQTT / SMTP 同样可在设置页通过 ui_api_set_* 覆盖，重启仍生效。
 *
 * ESP-NOW 帧协议参数（信道、魔数、最大 peer 数）不在这里，
 * 统一定义在共享组件 firmware/components/espnow_protocol/，主从两端共用。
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

#define TASK_PRIO_WIFI     3
#define TASK_PRIO_MQTT     3
#define TASK_PRIO_RADIO    5
#define TASK_PRIO_DATA     4
#define TASK_PRIO_ALERT    2

/* ================= 显示屏 (CO5300 QSPI) ================= */
#define DISPLAY_ENABLE      0   /* 0 = 无屏模式，跳过 LCD/触摸初始化；接上屏幕后改 1 */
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

/* ================= 消息队列容量 ================= */
#define QUEUE_RAW_CAP   16   /* xQueue_RawData: 接收 -> 处理 */
#define QUEUE_MQTT_CAP  8    /* xQueue_MqttTx: 处理 -> 发送(仅存 char* 指针) */

/* ================= ESP-NOW 工程开关 ================= */
/* 1 = 没有真实从机时，espnow_link_task 每 1s 注入一条模拟遥测，
 *     让下游 data_process / UI 有数据可显示；接上从机后务必置 0。 */
#define ESPNOW_SELF_TEST   0

/* ================= 网络开关 ================= */
/* 0 = 不连路由器、不启 MQTT，只跑 ESP-NOW + 屏幕。
 *     注意：ESP-NOW 仍然需要 Wi-Fi 驱动，espnow_link_init() 会自己把 STA 拉起来。
 * 1 = 连 Wi-Fi + MQTT（需要填下面的 WIFI_SSID / MQTT_BROKER_URI）。
 *
 * 从机固定使用信道 1；主机也在这里固定为信道 1。
 * 如果 NET_ENABLE=1，路由器必须也固定到 1 信道，否则主从收不到彼此。 */
#define NET_ENABLE 0

/* ================= 网络上行 (Wi-Fi / MQTT) ================= */
#define WIFI_SSID      "your_ssid"      /* TODO: 改成实际网络 */
#define WIFI_PASS      "your_password"
#define WIFI_MAX_RETRY 10
#define WIFI_NVS_NS    "wifi_creds"     /* WiFi 凭据持久化命名空间 */

#define MQTT_BROKER_URI "mqtt://broker.example.com:1883"  /* TODO: 改成实际 broker */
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
