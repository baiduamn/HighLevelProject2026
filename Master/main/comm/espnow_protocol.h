/**
 * @file espnow_protocol.h
 * @brief ESP-NOW 主从机共享协议定义 —— 主机与从机端工程共同 include 这一份。
 *
 * 【约定】帧格式只有这一处定义。两端任何一侧改协议，都必须改本文件，
 * 禁止在主机或从机各自另写一份结构体，否则会出现「能收到但解析全错」。
 *
 * 帧方向：
 *   从机 -> 主机 : ESPNOW_FRAME_TELEMETRY，payload.telemetry = SensorData_t
 *   主机 -> 从机 : ESPNOW_FRAME_CMD，      payload.cmd        = 命令 + 参数
 *   从机 -> 主机 : ESPNOW_FRAME_ACK，      payload.cmd        = 回显命令 + 状态码
 */
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ESPNOW_FRAME_MAGIC    0x5AA5u   /* 帧头魔数，过滤无关广播 */
#define ESPNOW_PROTO_VER      1u       /* 版本号，两端不一致直接丢帧 */
#define ESPNOW_CHANNEL        1        /* WiFi 信道，两端必须一致 */
#define ESPNOW_MAX_PEER       8        /* 主机最多登记的从机数 */
#define ESPNOW_PAYLOAD_BYTES  64       /* 需 >= sizeof(SensorData_t) */
#define ESPNOW_BROADCAST_ADDR { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }

/** 节点/数据类别（遥测帧的 type 字段） */
typedef enum {
    NODE_TEMP_HUM   = 1,   /* 温湿度子节点 */
    NODE_POWER      = 2,   /* 功率子节点   */
    NODE_VIBRATION  = 3,   /* 振动子节点   */
} sensor_type_t;

/** 单条传感器数据：定长，FreeRTOS 队列按值拷贝，禁止动态内存 */
typedef struct {
    uint8_t      src_mac[6];    /* 来源子节点 MAC */
    sensor_type_t type;         /* 数据类别       */
    uint16_t     seq;           /* 序号，用于丢包统计/去重 */
    int64_t      ts_ms;         /* 采集时间戳(ms) */
    float        values[4];     /* 温湿度{t,h} / 功率{p} / 振动{amp,freq} */
    size_t       n_values;      /* 有效数值个数   */
} SensorData_t;

/** 帧类型 */
typedef enum {
    ESPNOW_FRAME_TELEMETRY = 0x01,
    ESPNOW_FRAME_CMD       = 0x10,
    ESPNOW_FRAME_ACK       = 0x11,
} espnow_frame_type_t;

/** 主机下发给从机的命令字 */
typedef enum {
    ESPNOW_CMD_SET_INTERVAL  = 0x01,  /* arg = 上报周期(ms) */
    ESPNOW_CMD_SET_THRESHOLD = 0x02,  /* arg = 阈值 ×100 定点 */
    ESPNOW_CMD_REBOOT        = 0x03,  /* arg 忽略 */
} espnow_cmd_t;

#pragma pack(push, 1)

/** CMD / ACK 帧的载荷 */
typedef struct {
    uint8_t cmd;      /* espnow_cmd_t */
    int32_t arg;      /* CMD: 参数；ACK: 状态码(0=成功) */
} espnow_cmd_payload_t;

/** 按 frame.type 解释其中一支 */
typedef union {
    SensorData_t         telemetry;
    espnow_cmd_payload_t cmd;
    uint8_t              raw[ESPNOW_PAYLOAD_BYTES];
} espnow_payload_t;

/** 线上帧：定长、紧凑对齐，两端完全一致 */
typedef struct {
    uint16_t magic;
    uint8_t  ver;
    uint8_t  type;              /* espnow_frame_type_t */
    uint8_t  len;               /* payload 中有效字节数 */
    uint8_t  reserved;
    uint16_t seq;
    uint8_t  src_mac[6];
    espnow_payload_t payload;
} espnow_frame_t;

#pragma pack(pop)

/* ESP-NOW 单包上限 250 字节；sizeof(espnow_frame_t) 约 80 字节，余量充足 */

#ifdef __cplusplus
}
#endif
