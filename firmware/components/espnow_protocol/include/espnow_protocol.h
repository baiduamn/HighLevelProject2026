/**
 * @file espnow_protocol.h
 * @brief ESP-NOW 主从共享协议 —— 全项目唯一一份帧定义。
 *
 * 帧方向：
 *   从机 -> 主机 : TELEMETRY（周期遥测）、ACK（命令应答）
 *   主机 -> 从机 : CMD（下发周期 / 重启）
 *
 * 任何一侧改协议都必须改本文件，禁止在 hub/node 各自另写结构体。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ESPNOW_PROTO_MAGIC   0xE5u
#define ESPNOW_PROTO_VER     2u
/* 固定信道，主从必须一致。
 * 主机若通过 Wi-Fi 连了路由器（NET_ENABLE=1），路由器也必须固定到 1 信道；
 * 否则主机射频会切到 AP 的信道，从机还在 1 信道，双方收不到。 */
#define ESPNOW_CHANNEL       1
#define ESPNOW_MAX_NODES     8
#define ESPNOW_MAX_PAYLOAD   56
#define ESPNOW_BROADCAST_ADDR { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF }

/** 帧类型 */
typedef enum {
    ESPNOW_MSG_TELEMETRY = 0x01,  /* 从机 -> 主机 */
    ESPNOW_MSG_CMD       = 0x02,  /* 主机 -> 从机 */
    ESPNOW_MSG_ACK       = 0x03,  /* 从机 -> 主机 */
    ESPNOW_MSG_HEARTBEAT = 0x04,  /* 从机 -> 主机，暂未使用 */
} espnow_msg_type_t;

/** 节点角色，决定载荷里有哪些字段 */
typedef enum {
    NODE_ROLE_ENV   = 1,  /* AHT20 温湿度 + VEML7700 光照 */
    NODE_ROLE_POWER = 2,  /* DC01 PM2.5 + LTC4150 电量 */
} node_role_t;

/** 领域数据类型（内存模型，与线上字节无关） */
typedef enum {
    SENSOR_TYPE_ENV   = NODE_ROLE_ENV,
    SENSOR_TYPE_POWER = NODE_ROLE_POWER,
} sensor_type_t;

/** 主机下发的命令字 */
typedef enum {
    ESPNOW_CMD_SET_INTERVAL = 0x01,  /* arg = 上报周期(ms) */
    ESPNOW_CMD_REBOOT       = 0x02,  /* arg 忽略 */
} espnow_cmd_t;

/**
 * 领域模型：遥测帧解码后的统一内存结构。
 * values 约定：
 *   ENV   : [0]=温度(°C) [1]=湿度(%RH) [2]=照度(lux)
 *   POWER : [0]=PM2.5(ug/m3) [1]=净电荷(mAh) [2]=电流(mA)
 */
typedef struct {
    uint8_t       node_id;      /* 来自帧头的从机编号 1 ~ 8 */
    uint8_t       src_mac[6];
    sensor_type_t type;
    uint16_t      seq;
    int64_t       ts_ms;
    float         values[4];
    size_t        n_values;
} SensorData_t;

/* ---------------- 载荷（线上字节，紧凑对齐） ---------------- */
#pragma pack(push, 1)

typedef struct {
    int16_t  temp_c_x100;    /* 温度 ×100 */
    uint16_t humi_rh_x100;   /* 湿度 ×100 */
    uint16_t lux;            /* 照度 */
} env_payload_t;

typedef struct {
    uint16_t pm25_ugm3;      /* PM2.5 浓度 */
    int32_t  charge_uah;     /* 净电荷 µAh，正=充电（1 脉冲 ≈ 170.7µAh） */
    int16_t  current_ma_x10; /* 窗口平均电流 ×10 */
    uint16_t flags;
} power_payload_t;

typedef struct {
    uint8_t cmd;             /* espnow_cmd_t */
    int32_t arg;
} cmd_payload_t;

/**
 * 线上帧（约 66 字节，远低于 ESP-NOW 250 字节上限）。
 * magic/ver/type/node_id/role/seq/len/payload/crc16
 */
typedef struct {
    uint8_t  magic;
    uint8_t  ver;
    uint8_t  type;           /* espnow_msg_type_t */
    uint8_t  node_id;        /* 1 ~ ESPNOW_MAX_NODES */
    uint8_t  role;           /* node_role_t */
    uint16_t seq;
    uint8_t  len;            /* payload 有效字节数 */
    uint8_t  payload[ESPNOW_MAX_PAYLOAD];
    uint16_t crc16;          /* 覆盖 magic..payload 全部字节 */
} espnow_frame_t;

#pragma pack(pop)

/* ---------------- 工具函数 ---------------- */

/** CRC-16/CCITT-FALSE */
uint16_t espnow_crc16(const void *data, size_t len);

/** 填 magic/ver 并计算 crc16，发送前必须调用 */
void espnow_frame_finalize(espnow_frame_t *frame);

/** 校验长度、magic、ver、len、crc16 */
bool espnow_frame_valid(const espnow_frame_t *frame, size_t recv_len);

/** 把 SensorData_t 编码成 TELEMETRY 帧 */
bool espnow_encode_telemetry(uint8_t node_id, uint8_t role, uint16_t seq,
                             const SensorData_t *data, espnow_frame_t *out);

/** 把 TELEMETRY 帧解码成 SensorData_t（src_mac/ts_ms 由调用方补） */
bool espnow_decode_telemetry(const espnow_frame_t *frame, SensorData_t *out);

#ifdef __cplusplus
}
#endif
