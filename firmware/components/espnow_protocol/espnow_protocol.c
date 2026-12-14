#include "espnow_protocol.h"

#include <math.h>
#include <string.h>

uint16_t espnow_crc16(const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    uint16_t crc = 0xFFFF;

    for (size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)p[i] << 8;
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u)
                                  : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

void espnow_frame_finalize(espnow_frame_t *frame)
{
    if (frame == NULL) {
        return;
    }
    frame->magic = ESPNOW_PROTO_MAGIC;
    frame->ver   = ESPNOW_PROTO_VER;
    frame->crc16 = espnow_crc16(frame, offsetof(espnow_frame_t, crc16));
}

bool espnow_frame_valid(const espnow_frame_t *frame, size_t recv_len)
{
    if (frame == NULL || recv_len < sizeof(espnow_frame_t)) {
        return false;
    }
    if (frame->magic != ESPNOW_PROTO_MAGIC || frame->ver != ESPNOW_PROTO_VER) {
        return false;
    }
    if (frame->len > ESPNOW_MAX_PAYLOAD) {
        return false;
    }
    return frame->crc16 == espnow_crc16(frame, offsetof(espnow_frame_t, crc16));
}

bool espnow_encode_telemetry(uint8_t node_id, uint8_t role, uint16_t seq,
                             const SensorData_t *data, espnow_frame_t *out)
{
    if (data == NULL || out == NULL) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->type    = ESPNOW_MSG_TELEMETRY;
    out->node_id = node_id;
    out->role    = role;
    out->seq     = seq;

    if (role == NODE_ROLE_ENV) {
        env_payload_t p = { 0 };
        p.temp_c_x100  = (int16_t)lroundf(data->values[0] * 100.0f);
        p.humi_rh_x100 = (uint16_t)lroundf(data->values[1] * 100.0f);
        p.lux          = (uint16_t)lroundf(data->values[2]);
        memcpy(out->payload, &p, sizeof(p));
        out->len = (uint8_t)sizeof(p);
    } else if (role == NODE_ROLE_POWER) {
        power_payload_t p = { 0 };
        p.pm25_ugm3      = (uint16_t)lroundf(data->values[0]);
        p.charge_uah     = (int32_t)lroundf(data->values[1] * 1000.0f);
        p.current_ma_x10 = (int16_t)lroundf(data->values[2] * 10.0f);
        memcpy(out->payload, &p, sizeof(p));
        out->len = (uint8_t)sizeof(p);
    } else {
        return false;
    }

    espnow_frame_finalize(out);
    return true;
}

bool espnow_decode_telemetry(const espnow_frame_t *frame, SensorData_t *out)
{
    if (frame == NULL || out == NULL || frame->type != ESPNOW_MSG_TELEMETRY) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    out->node_id = frame->node_id;
    out->type    = (sensor_type_t)frame->role;
    out->seq     = frame->seq;

    if (frame->role == NODE_ROLE_ENV) {
        env_payload_t p;
        if (frame->len != sizeof(p)) {
            return false;
        }
        memcpy(&p, frame->payload, sizeof(p));
        out->values[0] = p.temp_c_x100 / 100.0f;
        out->values[1] = p.humi_rh_x100 / 100.0f;
        out->values[2] = (float)p.lux;
        out->n_values  = 3;
    } else if (frame->role == NODE_ROLE_POWER) {
        power_payload_t p;
        if (frame->len != sizeof(p)) {
            return false;
        }
        memcpy(&p, frame->payload, sizeof(p));
        out->values[0] = (float)p.pm25_ugm3;
        out->values[1] = p.charge_uah / 1000.0f;
        out->values[2] = p.current_ma_x10 / 10.0f;
        out->n_values  = 3;
    } else {
        return false;
    }

    return true;
}
