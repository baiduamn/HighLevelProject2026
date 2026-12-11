/**
 * @file sensor_data.h
 * @brief 领域模型兼容头：SensorData_t / sensor_type_t 已移入共享协议层。
 *
 * 保留本文件是为了不改动既有 core/ 代码的 include 习惯；
 * 真正定义在 main/comm/espnow_protocol.h，主机与从机共用同一份。
 */
#pragma once

#include "comm/espnow_protocol.h"
