/**
 * @file smtp_client.c
 * @brief 轻量 SMTP 客户端：TLS(SSL) 直连发信。
 *
 * 仅同步发送（阻塞式，在独立任务中调用）。基于 lwIP socket + mbedTLS。
 * 本实现聚焦「可靠发出 + 节流去重」，不追求 SMTP 全特性。
 */
#include "drivers/net/smtp_client.h"
#include "config/app_config.h"

#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "lwip/sockets.h"
#include "lwip/inet.h"
#include "lwip/netdb.h"
#include "mbedtls/ssl.h"
#include "mbedtls/entropy.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "smtp";

#define SMTP_NVS_NS "smtp_creds"   /* NVS 命名空间：持久化 SMTP 凭据 */

typedef struct {
    char server[128];
    int  port;
    smtp_security_t sec;
    char user[64];
    char pass[64];
    char from[64];
    char to[64];
} smtp_creds_t;

static smtp_creds_t s_creds = { 0 };
static bool         s_creds_loaded = false;  /* 是否已载入默认/NVS（惰性初始化） */
static int64_t      s_last_send_ms = -1;

/* ------------------------------------------------------------------ */
/* 凭据初始化与 NVS 持久化                                            */
/* ------------------------------------------------------------------ */
/* 首次调用时用 app_config.h 默认值填充运行态，再用 NVS 覆盖已保存项。
 * 这样「出厂默认 + 用户配置持久化」两不误。 */
static void smtp_creds_apply_defaults(void)
{
    if (s_creds_loaded) return;
    memset(&s_creds, 0, sizeof(s_creds));

    snprintf(s_creds.server, sizeof(s_creds.server), "%s", SMTP_SERVER);
    s_creds.port = SMTP_PORT;
    s_creds.sec  = (SMTP_USE_SSL ? SMTP_SSL_465 : SMTP_STARTTLS_587);
    snprintf(s_creds.user, sizeof(s_creds.user), "%s", SMTP_USER);
    snprintf(s_creds.pass, sizeof(s_creds.pass), "%s", SMTP_PASS);
    snprintf(s_creds.from, sizeof(s_creds.from), "%s", SMTP_FROM);
    snprintf(s_creds.to,   sizeof(s_creds.to),   "%s", SMTP_TO);

    /* 用 NVS 覆盖已持久化的用户配置 */
    nvs_handle_t h;
    if (nvs_open(SMTP_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        size_t  sz;
        int32_t port32 = s_creds.port;
        uint8_t sec    = (uint8_t)s_creds.sec;
        bool  has = false;
        sz = sizeof(s_creds.server);
        if (nvs_get_str(h, "server", s_creds.server, &sz) == ESP_OK) has = true;
        if (nvs_get_i32(h, "port", &port32) == ESP_OK) { s_creds.port = (int)port32; has = true; }
        if (nvs_get_u8(h, "sec", &sec) == ESP_OK) { s_creds.sec = (smtp_security_t)sec; has = true; }
        sz = sizeof(s_creds.user);
        if (nvs_get_str(h, "user", s_creds.user, &sz) == ESP_OK) has = true;
        sz = sizeof(s_creds.pass);
        if (nvs_get_str(h, "pass", s_creds.pass, &sz) == ESP_OK) has = true;
        sz = sizeof(s_creds.from);
        if (nvs_get_str(h, "from", s_creds.from, &sz) == ESP_OK) has = true;
        sz = sizeof(s_creds.to);
        if (nvs_get_str(h, "to",   s_creds.to,   &sz) == ESP_OK) has = true;
        nvs_close(h);
        if (has) ESP_LOGI(TAG, "SMTP settings loaded from NVS");
    }
    s_creds_loaded = true;
}

/* 将当前运行态凭据持久化到 NVS */
static esp_err_t smtp_creds_save_nvs(void)
{
    nvs_handle_t h;
    esp_err_t ret = nvs_open(SMTP_NVS_NS, NVS_READWRITE, &h);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(ret));
        return ret;
    }
    uint8_t sec = (uint8_t)s_creds.sec;
    nvs_set_str(h, "server", s_creds.server);
    nvs_set_i32(h, "port", s_creds.port);
    nvs_set_u8(h, "sec", sec);
    nvs_set_str(h, "user", s_creds.user);
    nvs_set_str(h, "pass", s_creds.pass);
    nvs_set_str(h, "from", s_creds.from);
    nvs_set_str(h, "to",   s_creds.to);
    ret = nvs_commit(h);
    nvs_close(h);
    if (ret == ESP_OK) ESP_LOGI(TAG, "SMTP settings saved to NVS");
    else ESP_LOGE(TAG, "nvs_commit failed: %s", esp_err_to_name(ret));
    return ret;
}

/* ------------------------------------------------------------------ */
/* 网络连接检查                                                        */
/* ------------------------------------------------------------------ */
bool smtp_is_ready(void)
{
    esp_netif_t *netif = esp_netif_get_default_netif();
    if (netif == NULL) return false;
    esp_netif_ip_info_t ip;
    if (esp_netif_get_ip_info(netif, &ip) != ESP_OK) return false;
    return ip.ip.addr != 0;
}

/* ------------------------------------------------------------------ */
/* SMTP TCP/TLS 连接抽象（BSD socket over mbedtls）                     */
/* ------------------------------------------------------------------ */
typedef struct {
    int            fd;
    mbedtls_ssl_context      ssl;
    mbedtls_ssl_config       conf;
    mbedtls_x509_crt         cacert;
    mbedtls_entropy_context  entropy;
    mbedtls_ctr_drbg_context ctr_drbg;
    bool  tls_active;
} smtp_conn_t;

static void conn_close(smtp_conn_t *c)
{
    if (c->tls_active) {
        mbedtls_ssl_close_notify(&c->ssl);
        mbedtls_ssl_free(&c->ssl);
        mbedtls_ssl_config_free(&c->conf);
        mbedtls_x509_crt_free(&c->cacert);
        mbedtls_ctr_drbg_free(&c->ctr_drbg);
        mbedtls_entropy_free(&c->entropy);
        c->tls_active = false;
    }
    if (c->fd >= 0) {
        close(c->fd);
        c->fd = -1;
    }
}

static ssize_t conn_read(smtp_conn_t *c, void *buf, size_t len)
{
    if (!c->tls_active) return lwip_read(c->fd, buf, len);
    /* mbedTLS 在握手时就可能已把下一条数据(220 欢迎语)读进内部缓冲区；
     * 若读到一半/WANT_* 时不应视为失败，短暂等待后重试，避免偶发读不到。 */
    for (int i = 0; i < 6; i++) {
        int r = mbedtls_ssl_read(&c->ssl, (unsigned char*)buf, len);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        return r;
    }
    return MBEDTLS_ERR_SSL_WANT_READ;
}

static ssize_t conn_write(smtp_conn_t *c, const void *buf, size_t len)
{
    if (c->tls_active) return mbedtls_ssl_write(&c->ssl, (const unsigned char*)buf, len);
    return lwip_write(c->fd, buf, len);
}

/* 读取一行响应（以 CRLF 结束），返回开头 3 位状态码 */
static int conn_read_line(smtp_conn_t *c, char *line, int cap)
{
    int  n    = 0;
    char cch  = 0;
    char prev = 0;
    while (n < cap - 1) {
        if (conn_read(c, &cch, 1) <= 0) break;
        line[n++] = cch;
        if (prev == '\r' && cch == '\n') break; /* CRLF 收尾 */
        prev = cch;
    }
    line[n] = '\0';
    if (n < 3) return -1;
    return (line[0]-'0')*100 + (line[1]-'0')*10 + (line[2]-'0');
}

/* 读取一个完整响应：消费所有多行续行（行首 4 字符为 '-' 则继续读，
 * 直到出现 "NNN " 结束行），避免残留行污染后续命令的响应。 */
static int conn_read_response(smtp_conn_t *c, char *line, int cap)
{
    int code = conn_read_line(c, line, cap);
    if (code < 0) return -1;
    while ((int)strlen(line) >= 4 && line[3] == '-') {
        code = conn_read_line(c, line, cap);
        if (code < 0) break;
    }
    return code;
}

static int conn_cmd(smtp_conn_t *c, const char *cmd, char *resp, int cap)
{
    size_t clen = strlen(cmd);
    if (conn_write(c, cmd, clen) != (ssize_t)clen) return -1;
    if (resp) return conn_read_response(c, resp, cap);
    return 0; /* 不期望回复 */
}

/* 发送整行命令并校验期望状态码（expect 前三位） */
static int expect_status(smtp_conn_t *c, const char *cmd, int expect)
{
    char line[512];
    int code = conn_cmd(c, cmd, line, sizeof(line));
    if (code != expect) {
        ESP_LOGE(TAG, "cmd '%s' -> %s", cmd, line);
        return -1;
    }
    return 0;
}

/* 建立连接：TCP -> 可选 TLS -> 返回 tls conn */
static esp_err_t smtp_connect(smtp_conn_t *c, const smtp_creds_t *cfg)
{
    memset(c, 0, sizeof(*c));
    c->fd = -1;

    /* 1. TCP 连接（支持域名解析） */
    struct addrinfo hints = { 0 };
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo(cfg->server, NULL, &hints, &res) != 0 || res == NULL) {
        ESP_LOGE(TAG, "getaddrinfo '%s' failed (bad host?)", cfg->server);
        return ESP_ERR_INVALID_ARG;
    }
    struct sockaddr_in *sa = (struct sockaddr_in *)res->ai_addr;
    sa->sin_port = htons((uint16_t)cfg->port);

    c->fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (c->fd < 0) {
        freeaddrinfo(res);
        ESP_LOGE(TAG, "socket() failed");
        return ESP_ERR_NO_MEM;
    }

    struct timeval tv = { .tv_sec = 10, .tv_usec = 0 };
    setsockopt(c->fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(c->fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    if (connect(c->fd, res->ai_addr, res->ai_addrlen) != 0) {
        int en = errno;
        freeaddrinfo(res);
        conn_close(c);
        ESP_LOGE(TAG, "connect %s:%d failed errno=%d", cfg->server, cfg->port, en);
        return ESP_FAIL;
    }
    freeaddrinfo(res);

    /* 2. 465 全加密：直接升级 TLS */
    if (cfg->sec == SMTP_SSL_465) {
        mbedtls_ssl_init(&c->ssl);
        mbedtls_ssl_config_init(&c->conf);
        mbedtls_x509_crt_init(&c->cacert);
        mbedtls_entropy_init(&c->entropy);
        mbedtls_ctr_drbg_init(&c->ctr_drbg);

        if (mbedtls_ctr_drbg_seed(&c->ctr_drbg, mbedtls_entropy_func, &c->entropy,
                                  (const unsigned char*)"smtp", 4) != 0 ||
            mbedtls_ssl_config_defaults(&c->conf, MBEDTLS_SSL_IS_CLIENT,
                                        MBEDTLS_SSL_TRANSPORT_STREAM,
                                        MBEDTLS_SSL_PRESET_DEFAULT) != 0) {
            conn_close(c);
            return ESP_FAIL;
        }
        mbedtls_ssl_conf_authmode(&c->conf, MBEDTLS_SSL_VERIFY_NONE); /* 自签/公网省略证书链校验 */
        mbedtls_ssl_conf_rng(&c->conf, mbedtls_ctr_drbg_random, &c->ctr_drbg);

        mbedtls_ssl_setup(&c->ssl, &c->conf);
        mbedtls_ssl_set_bio(&c->ssl, &c->fd, mbedtls_net_send, mbedtls_net_recv, NULL);

        while (1) {
            int r = mbedtls_ssl_handshake(&c->ssl);
            if (r == 0) break;
            if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
                ESP_LOGE(TAG, "TLS handshake failed -0x%04X", (unsigned)-r);
                conn_close(c);
                return ESP_FAIL;
            }
        }
        c->tls_active = true;
    }
    /* 3. 587 STARTTLS：先明文握手，EHLO 后用 STARTTLS 升级 */
    else {
        char line[512];
        /* 服务器问候(220)留待 smtp_send_mail 统一读取，这里不读。
         * 立即发 EHLO 前仍需先等服务器欢迎语，故在此消费它。 */
        int code = conn_read_response(c, line, sizeof(line)); /* 明文 220 问候 */
        if (code != 220) { ESP_LOGE(TAG, "greeting: %s", line); conn_close(c); return ESP_FAIL; }
        if (expect_status(c, "EHLO gateway\r\n", 250) != 0) { conn_close(c); return ESP_FAIL; }
        if (expect_status(c, "STARTTLS\r\n", 220) != 0) { conn_close(c); return ESP_FAIL; }

        mbedtls_ssl_init(&c->ssl);
        mbedtls_ssl_config_init(&c->conf);
        mbedtls_entropy_init(&c->entropy);
        mbedtls_ctr_drbg_init(&c->ctr_drbg);
        mbedtls_ctr_drbg_seed(&c->ctr_drbg, mbedtls_entropy_func, &c->entropy,
                              (const unsigned char*)"smtp", 4);
        mbedtls_ssl_config_defaults(&c->conf, MBEDTLS_SSL_IS_CLIENT,
                                    MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
        mbedtls_ssl_conf_authmode(&c->conf, MBEDTLS_SSL_VERIFY_NONE);
        mbedtls_ssl_conf_rng(&c->conf, mbedtls_ctr_drbg_random, &c->ctr_drbg);
        mbedtls_ssl_setup(&c->ssl, &c->conf);
        mbedtls_ssl_set_bio(&c->ssl, &c->fd, mbedtls_net_send, mbedtls_net_recv, NULL);
        while (1) {
            int r = mbedtls_ssl_handshake(&c->ssl);
            if (r == 0) break;
            if (r != MBEDTLS_ERR_SSL_WANT_READ && r != MBEDTLS_ERR_SSL_WANT_WRITE) {
                ESP_LOGE(TAG, "STARTTLS handshake failed -0x%04X", (unsigned)-r);
                conn_close(c);
                return ESP_FAIL;
            }
        }
        c->tls_active = true;
    }
    return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* 公开接口                                                            */
/* ------------------------------------------------------------------ */
esp_err_t smtp_client_set_creds(const char *server, int port, smtp_security_t sec,
                                const char *user, const char *pass,
                                const char *from, const char *to)
{
    smtp_creds_apply_defaults();
    if (server) snprintf(s_creds.server, sizeof(s_creds.server), "%s", server);
    if (port)   s_creds.port = port;
    s_creds.sec = sec;
    if (user)   snprintf(s_creds.user, sizeof(s_creds.user), "%s", user);
    if (pass)   snprintf(s_creds.pass, sizeof(s_creds.pass), "%s", pass);
    if (from)   snprintf(s_creds.from, sizeof(s_creds.from), "%s", from);
    if (to)     snprintf(s_creds.to,   sizeof(s_creds.to),   "%s", to);
    return smtp_creds_save_nvs(); /* 持久化，重启后仍生效 */
}

void smtp_client_get_creds(char *server, size_t server_len, int *port, smtp_security_t *sec,
                           char *user, size_t user_len, char *pass, size_t pass_len,
                           char *from, size_t from_len, char *to, size_t to_len)
{
    smtp_creds_apply_defaults();
    if (server && server_len) snprintf(server, server_len, "%s", s_creds.server);
    if (port)   *port = s_creds.port;
    if (sec)    *sec  = s_creds.sec;
    if (user && user_len) snprintf(user, user_len, "%s", s_creds.user);
    if (pass && pass_len) snprintf(pass, pass_len, "%s", s_creds.pass);
    if (from && from_len) snprintf(from, from_len, "%s", s_creds.from);
    if (to   && to_len)   snprintf(to,   to_len,   "%s", s_creds.to);
}

static void b64_encode(const unsigned char *in, size_t inlen, char *out)
{
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t i = 0, o = 0;
    while (i + 2 < inlen) {
        uint32_t v = (in[i]<<16)|(in[i+1]<<8)|in[i+2];
        out[o++]=tbl[(v>>18)&63]; out[o++]=tbl[(v>>12)&63];
        out[o++]=tbl[(v>>6)&63];  out[o++]=tbl[v&63];
        i += 3;
    }
    if (inlen - i == 1) {
        uint32_t v = in[i]<<16;
        out[o++]=tbl[(v>>18)&63]; out[o++]=tbl[(v>>12)&63]; out[o++]='='; out[o++]='=';
    } else if (inlen - i == 2) {
        uint32_t v = (in[i]<<16)|(in[i+1]<<8);
        out[o++]=tbl[(v>>18)&63]; out[o++]=tbl[(v>>12)&63]; out[o++]=tbl[(v>>6)&63]; out[o++]='=';
    }
    out[o] = '\0';
}

esp_err_t smtp_send_mail(const char *subject, const char *body, bool strict_mode)
{
    smtp_creds_apply_defaults(); /* 确保凭据已载入（默认 + NVS） */
    if (!smtp_is_ready()) {
        ESP_LOGW(TAG, "network not ready, skip");
        return ESP_ERR_ESP_NETIF_IF_NOT_READY;
    }
    if (s_creds.server[0] == '\0' || s_creds.user[0] == '\0' ||
        s_creds.from[0] == '\0' || s_creds.to[0] == '\0') {
        ESP_LOGE(TAG, "SMTP creds not configured");
        return ESP_ERR_INVALID_STATE;
    }

    /* 节流去重：严格模式下，间隔不足则拒绝，防止重复触发连发 */
    int64_t now_ms = esp_timer_get_time() / 1000;
    if (strict_mode && s_last_send_ms >= 0 &&
        (now_ms - s_last_send_ms) < SMTP_MIN_SEND_INTERVAL_MS) {
        ESP_LOGW(TAG, "throttled: last send %lld ms ago", (long long)(now_ms - s_last_send_ms));
        return ESP_ERR_INVALID_STATE;
    }

    /* 瞬时断网/弱信号可导致中途失败：在同一节流窗口内做少量重试，提高成功率。
     * 只有最后一次成功才计 s_last_send_ms，避免重试被节流误伤。 */
    const int MAX_ATTEMPTS = 3;
    esp_err_t send_err = ESP_FAIL;
    for (int attempt = 1; attempt <= MAX_ATTEMPTS; attempt++) {
        if (attempt > 1) {
            ESP_LOGW(TAG, "send attempt %d/%d, retrying...", attempt, MAX_ATTEMPTS);
            vTaskDelay(pdMS_TO_TICKS(2000));
        }

        smtp_conn_t c;
        if (smtp_connect(&c, &s_creds) != ESP_OK) {
            send_err = ESP_ERR_ESP_NETIF_IF_NOT_READY;
            continue;
        }

        int rc = 0;
        char line[512];
        char b64_buf[256];

        do {
            /* 220 欢迎语：仅 465 全加密需在 TLS 建立后读取；
             * 587 STARTTLS 的 220 已在明文阶段(STARTTLS 响应)给过，握手后直接 EHLO。 */
            if (s_creds.sec != SMTP_STARTTLS_587) {
                int greet = conn_read_response(&c, line, sizeof(line));
                if (greet != 220) {
                    ESP_LOGE(TAG, "greeting -> %s (code=%d)", line, greet);
                    rc = -1;
                    break;
                }
            }

            rc |= expect_status(&c, "EHLO gateway\r\n", 250);

            /* AUTH LOGIN */
            rc |= expect_status(&c, "AUTH LOGIN\r\n", 334);
            b64_encode((const unsigned char*)s_creds.user, strlen(s_creds.user), b64_buf);
            snprintf(line, sizeof(line), "%s\r\n", b64_buf);
            rc |= expect_status(&c, line, 334);
            b64_encode((const unsigned char*)s_creds.pass, strlen(s_creds.pass), b64_buf);
            snprintf(line, sizeof(line), "%s\r\n", b64_buf);
            rc |= expect_status(&c, line, 235);

            /* MAIL FROM / RCPT TO */
            snprintf(line, sizeof(line), "MAIL FROM:<%s>\r\n", s_creds.from);
            rc |= expect_status(&c, line, 250);
            snprintf(line, sizeof(line), "RCPT TO:<%s>\r\n", s_creds.to);
            rc |= expect_status(&c, line, 250);

            /* DATA + 正文 */
            rc |= expect_status(&c, "DATA\r\n", 354);
            char body_buf[1024];
            snprintf(body_buf, sizeof(body_buf),
                     "From: <%s>\r\nTo: <%s>\r\nSubject: %s\r\n\r\n%s\r\n.\r\n",
                     s_creds.from, s_creds.to, subject, body);
            rc |= expect_status(&c, body_buf, 250);

            /* QUIT */
            (void)conn_cmd(&c, "QUIT\r\n", line, sizeof(line));
        } while (0);

        conn_close(&c);
        if (rc == 0) {
            send_err = ESP_OK;
            break;
        }
        ESP_LOGE(TAG, "attempt %d/%d failed rc=%d",
                 attempt, MAX_ATTEMPTS, rc);
        send_err = ESP_FAIL;
    }

    if (send_err == ESP_OK) {
        s_last_send_ms = now_ms;
        ESP_LOGI(TAG, "mail sent OK (%s)", subject);
        return ESP_OK;
    }
    ESP_LOGE(TAG, "SMTP transaction failed after %d attempts", MAX_ATTEMPTS);
    return send_err;
}