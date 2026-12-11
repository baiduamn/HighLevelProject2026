/**
 * @file smtp_client.h
 * @brief 轻量 SMTP 客户端：TLS(SSL) 直连发信。
 *
 * 基于 lwIP socket + mbedTLS。支持 465 全加密 / 587 STARTTLS。
 * 凭据来源：app_config.h 默认值，可被 NVS 覆盖（见 smtp_client_set_creds）。
 */
#pragma once

#include "esp_err.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** SMTP 连接方式 */
typedef enum {
    SMTP_SSL_465 = 0,   /* 直接 TLS 加密 (465)   */
    SMTP_STARTTLS_587,  /* 明文握手后升级 TLS (587) */
} smtp_security_t;

/** 应用 SMTP 凭据到运行态（NVS 覆盖 default 配置）。可传 NULL 表示不修改该项。
 * 设置成功后会同步持久化到 NVS（命名空间 smtp_creds），重启后仍生效。 */
esp_err_t smtp_client_set_creds(const char *server, int port, smtp_security_t sec,
                                const char *user, const char *pass,
                                const char *from, const char *to);

/** 读取当前生效的 SMTP 配置到各缓冲区（供 CLI 展示）。缓冲区不足时相应截断。 */
void smtp_client_get_creds(char *server, size_t server_len, int *port, smtp_security_t *sec,
                           char *user, size_t user_len, char *pass, size_t pass_len,
                           char *from, size_t from_len, char *to, size_t to_len);

/**
 * 发送一封邮件。正文含给定标题与正文。带节流：两次实际发送间隔不足
 * SMTP_MIN_SEND_INTERVAL_MS 会被拒绝(EPS_ERR_TIMEOUT)并返回 ESP_ERR_INVALID_STATE，
 * 避免重复触发连发。strict_mode=0 时弱节流（用于测试仍能发）。
 */
esp_err_t smtp_send_mail(const char *subject, const char *body, bool strict_mode);

/** 网络未连接时返回 false。 */
bool smtp_is_ready(void);

#ifdef __cplusplus
}
#endif