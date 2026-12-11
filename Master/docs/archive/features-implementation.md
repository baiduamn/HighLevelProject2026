# ESP32-S3 网关功能实现说明

> 基于 ESP-IDF v5.5 的 ESP32-S3 边缘物联网网关，双核 FreeRTOS。
> 本文按模块说明各功能的**实现方式、对外接口、配置项**，并标注当前状态（✅ 已实现 / 🔶 待完成）。

***

## 1. 系统架构与任务调度 ✅

### 双核分配（`app_config.h`）

| Core   | 职责          | 任务                             |
| ------ | ----------- | ------------------------------ |
| Core 0 | 网络侧（易阻塞 IO） | `wifi`、`mqtt`、`key`            |
| Core 1 | 业务/实时侧      | `espnow`、`i2c`、`dproc`、`alert` |

- `xTaskCreatePinnedToCore()` 实现核亲和绑定

- 任务优先级：RADIO(5) > DATA(4) > WIFI/MQTT(3) > ALERT/KEY(2) > LED(1)

- 关键性能项 `esp_pm_configure()`：CPU max 保留默认 240MHz、min 80MHz，动态调频

### 进程间通信（`utils/app_ipc.h`）

- `xQueue_RawData`（16）：`SensorData_t` 值拷贝，接收→处理

- `xQueue_MqttTx`（8）：`char*` 指针（malloc 的 JSON），处理→发送，mqtt 任务 free

- `xEventGroupNet`：`NET_BIT_CONNECTED` / `NET_BIT_MQTT_READY` / `ALARM_BIT_ACTIVE`

### 集中配置

- `config/app_config.h`（所有可调参，禁止魔法数字）

- `config/pinmap.h`（硬件管脚）

- `sdkconfig.defaults`（IDF 级配置，含分区/PSRAM/PM/LVGL）

***

## 2. WiFi 连接管理 ✅

**文件**：`core/net/wifi_keepalive.c`

### 功能

- STA 模式，事件回调驱动连接/重连（`WIFI_EVENT`）/ 断线自动重试（上限 `WIFI_MAX_RETRY`=10）

- 连接成功后把 SSID/密码持久化 NVS（`wifi_creds`），开机自动回连

- 支持 CLI 动态 set / disconnect / erase 凭据

### 重启流程

1. `esp_wifi` 启动 → `esp_wifi_connect()` → `GOT_IP` 置 `NET_BIT_CONNECTED`
2. `GOT_IP` 时保存凭据 + 触发 `sntp_time_start()`（联网后对时）
3. 断连 → 清位 → 重试；用户主动断开（`disconnect`）阻止自动重连

### CLI

```
wifi set <ssid> <pass> | show | status | disconnect | erase
```

***

## 3. MQTT 上下行闭环 ✅

**文件**：`core/net/mqtt_comm.c` / `core/cmd/cmd_handler.c`

### 上行（数据 / 状态 / OTA 事件）

- 数据统一由 `data_process` 组包，push `char*` 到 `xQueue_MqttTx`，mqtt 任务 publish 后 free

- 主题 `lab/gateway/data`，QoS 1（可配），明文 TCP `mqtt://120.25.223.167:1883`

### 下行（命令）

- 订阅主题 `lab/gateway/cmd`，收到 JSON → `cmd_handler_dispatch()` 解析

- 命令集与协议（`cmd_handler.h`）：

  | cmd    | 说明           | 例                                               |
  | ------ | ------------ | ----------------------------------------------- |
  | reboot | 重启设备         | `{"cmd":"reboot"}`                              |
  | status | 主动上报设备状态     | `{"cmd":"status"}`                              |
  | log    | 动态改日志等级(0-5) | `{"cmd":"log","level":3}`                       |
  | alert  | 拉高/清除告警      | `{"cmd":"alert","state":1}`                     |
  | ota    | 远程升级         | `{"cmd":"ota","url":"http://...","ver":"v1.1"}` |

- 未知 cmd / 非法 JSON：仅打日志不阻塞

### 配置持久化

- CLI `mqtt config <uri> <user> <pass> [pub] [sub] [qos]` → NVS `mqtt_cfg`

- 空 user/pass 表示匿名（必须传空串不跳过）

- 断线自动重连（`NET_BIT_MQTT_READY` 维护在线标志）

### CLI

```
mqtt show | config ... | reconnect
```

***

## 4. SMTP 邮件告警 ✅

**文件**：`core/net/smtp_client.c`

### 特性

- lwIP socket + mbedTLS，双模式：

  - **465 SSL** 直接 SSL 加密

  - **587 STARTTLS** 先明文后升级 TLS

- Base64 鉴权（AUTH LOGIN）

- **非阻塞 TLS 握手重试**：识别 `WANT_READ/WRITE`，最多 6 次重试 + 延时，攻克 `greeting code=-1` 幽灵失败

- 完整读取多行服务器响应（`250-...` 分段）

- **节流防抖**：`SMTP_MIN_SEND_INTERVAL_MS`(60s)，未到间隔拒绝重复发送；`smtp send weak` 跳过间隔用于测试

- 邮件正文带**实时数据快照**（`data_process_get_latest()`，互斥锁保护）

- 发送任务独立（栈 8192），不阻塞 REPL

### 配置持久化

- CLI `smtp config` → NVS `smtp_creds`，开机自动加载覆盖默认

### CLI

```
smtp show | config <server> <port> <user> <pass> <from> <to> <ssl> | send [weak]
```

***

## 5. OTA 远程升级 ✅（本次新增，已实测通过）

**文件**：`core/net/ota_update.c` / 分区表 `partitions.csv`

### 架构：控制面 / 数据面解耦

- **控制面** = MQTT 下行，只发 `{"cmd":"ota","url":"...","ver":"..."}` 一条 JSON

- **数据面** = `esp_https_ota`，独立任务从 HTTP(S) 拉取 bin 写备用分区

### 分区表（16MB）

```
nvs 0x9000 / phy 0xf000 / otadata 0x10000 / ota_0 0x20000(4M) / ota_1 0x420000(4M) / storage 0x820000(~7.9M)
```

- nvs/phy 偏移不变 → 凭据跨升级保留

- storage 扩容到 \~7.9M（为 SPIFFS 断网续传预留）

### 三层防变砖

1. **包校验**：下载完成 `esp_ota_verify`，坏文件不落盘
2. **启动自检**：新固件活 30s → `esp_ota_mark_app_valid_cancel_rollback()` 确认健康
3. **崩溃计数回滚**：`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`，连续 panic 自动回退旧分区

### 可观测性

- 每 10% 进度上报 `{"event":"ota_progress","progress":N}`

- 结束上报 `ota_done` / `ota_failed`（失败不影响当前固件运行）

### 服务器

- Python http.server / Nginx 托管 `sample_project.bin`

- 演示允许 HTTP（`CONFIG_ESP_HTTPS_OTA_ALLOW_HTTP`），生产应 HTTPS+证书

### CLI

```
ota              # 分区/版本/状态/进度
ota start <url> [ver]
ota rollback     # 主动回退前分区并重启
```

### ⚠️ 首次烧录注意

分区表重构后**必须** **`idf.py reconfigure`**；storage 起始偏移改变，若已有 SPIFFS 数据会丢（当前为空，无损）。

***

## 6. CLI 交互调试 ✅

**文件**：`utils/console_cli.c`

### 机制

- esp\_console 原生 REPL（UART），prompt `gw>`

- 命令用 argtable3 结构化解析，支持 tab 补全

- 后台任务 `CLI_REPL_STACK` 运行，不阻塞 main

### 命令总览

| 命令                                 | 功能                |
| ---------------------------------- | ----------------- |
| version / heap / reboot / tasklist | 基础                |
| wifi                               | 凭据管理              |
| mqtt                               | broker 配置/重连      |
| smtp                               | 邮件配置/发送           |
| ota                                | 升级/回滚             |
| power                              | 屏幕/光睡/深睡          |
| alert                              | 告警锁存控制            |
| log                                | 日志等级 list/get/set |
| i2c / spiffs                       | 总线扫描/缓存测试         |

***

## 7. 统一数据入口 Ingress ✅

**文件**：`core/radio/ingress.h`

### 设计

- 所有下行通道（ESP-NOW / I2C / 未来）统一调 `ingress_push(source, &snap)`

- 业务 `data_process` 只面向 `xQueue_RawData`，**不感知物理通道**

- 通道枚举 `INGRESS_SRC_ESP_NOW` / `INGRESS_SRC_I2C` 用于优先级/统计

- 新增通道零侵入，`INGRESS_ENABLE_*` 编译期开关可裁剪

```
ESP-NOW  ─┐
          ├─> ingress_push() ─> xQueue_RawData ─> data_process（阈值/组包/上行）
I2C      ─┘
```

***

## 8. 近场通信：ESP-NOW + I2C ✅

### ESP-NOW（`core/radio/espnow_rx.c`）

- 免连接点对点，channel 1，最多 8 peer

- 接收遥测 → 组 `SensorData_t` → `ingress_push(INGRESS_SRC_ESP_NOW)`

- `ESPNOW_IDLE_SELF_TEST=0`：生产关闭自检注入（默认）

### I2C Master（`core/radio/i2c_master.c`）

- `I2C_NUM_0`（SDA41/SCL42）400kHz fast mode

- 任务轮询扫描 0x20-0x60，探测在线模块

- 收到的模块数据 → `ingress_push(INGRESS_SRC_I2C)`

***

## 9. 内部 RTC + SNTP 时间同步 ✅

**文件**：`core/net/sntp_time.c`

- SNTP 3 服务器容灾（`cn.pool.ntp.org` / `ntp.aliyun.com` / `time.nist.gov`），需 `CONFIG_LWIP_SNTP_MAX_SERVERS=3`

- 对时成功后基准落 NVS `rtc_time`（epoch + monotonic），跨 warm-reboot 时间连续

- 统一取时接口 `sntp_time_now_ms()`（业务层真实时间戳）

- 时区东八区 `CST-8`

- 触发链：`GOT_IP` → `sntp_time_start()` 对时

- **日志时间戳已关闭**（`SNTP_LOG_TIMESTAMP=0`，自定义 vprintf 会引入启动期输出竞争/吞日志，回归 IDF 原生；真实时间在业务层取用）

***

## 10. SPIFFS 断网缓存 🔶（挂载✅ / 续传待实现）

**文件**：`core/storage/spiffs_store.c`

- 已实现挂载分区 `storage` → `/spiffs`，当前 \~7.9M（OTA 后扩容）

- 预留接口：`SPIFFS_CACHE_FILE` / `SPIFFS_MAX_RECORDS`(2000)

- **断网落盘 + 重连批量续传逻辑尚未实现**（属数据引擎 P0 的一部分）

***

## 11. 数据清洗与阈值告警引擎 🔶（占位）

**文件**：`core/data/data_process.c`

- `SensorData_t` 已定义，`data_process_get_latest()` 已就绪（互斥保护，供 smtp/status 取最新值）

- 阈值宏已占位（`ALARM_TH_TEMP_HI` / `VIB_AMP` 等）

- **物理量换算 + 阈值触发 alert + 组包上行待实现**（P0 主线）

***

## 12. 告警与状态灯 ✅

**文件**：`core/alert/alert.c`

- **锁存告警**：`alert_raise()` 拉高并保持，`alert_clear()` 手动消除（不可自动清）

- WS2812 状态 LED：正常绿灯呼吸 / 告警红灯快闪（RMT 驱动）

- `alert_is_active()` 供下行命令 / status 上报复用

- CLI：`alert show | raise | clear`

***

## 13. 显示屏 + 触摸 + LVGL ✅

**文件**：`core/display/display_lvgl.c` / `ui/`

- CO5300 QSPI 460x460 屏 + CST820 电容触控（独立 `I2C_NUM_1`，与下行 I2C0 隔离）

- LVGL 9 + esp\_lvgl\_adapter 适配，刷新区域 2 像素对齐回调

- SquareLine Studio 多屏 UI（Home / Setting，触摸切换）

- 驱动失败不阻断无屏运行（headless 降级）

- PSRAM（octal 80M）保障 LVGL 大缓冲与任务栈

***

## 14. 按键与电源 ✅

**文件**：`core/ctrl/key_ctrl.c` / `core/ctrl/power.c`

### 按键（GPIO5，active low）

- 短按(≥60ms) → 开关屏幕；长按(≥2000ms) → 深睡关机

- **防开机误触**：启动 90ms 稳定期 + 真实电平校准初值 + `press_ms!=0` 哨兵

### 电源

- esp\_pm 动态调频 + Tickless 自动 Light Sleep（`esp_pm_configure` CPU min 80MHz）

- Deep Sleep 按键 RTC 唤醒：`gpio_hold_en` 保持 GPIO 电平，根治深睡立即误唤醒

- CLI：`power screen <on|off> | light <on|off> | sleep`

***

## 附：模块-文件-接口速查

| 模块      | 头文件                           | 核心接口                                                                |
| ------- | ----------------------------- | ------------------------------------------------------------------- |
| IPC     | `utils/app_ipc.h`             | `app_ipc_init`、队列/事件组句柄                                             |
| WiFi    | `core/net/wifi_keepalive.h`   | `wifi_keepalive_init/load_creds/erase_creds`、`wifi_keepalive_task`  |
| MQTT    | `core/net/mqtt_comm.h`        | `mqtt_comm_init`、`mqtt_comm_task`                                   |
| SMTP    | `core/net/smtp_client.h`      | `smtp_client_init/set_creds/send_mail`                              |
| OTA     | `core/net/ota_update.h`       | `ota_update_start/get_state/get_progress/boot_confirm/rollback_now` |
| SNTP    | `core/net/sntp_time.h`        | `sntp_time_init/start/is_synced/now_ms`                             |
| Ingress | `core/radio/ingress.h`        | `ingress_push`                                                      |
| ESP-NOW | `core/radio/espnow_rx.h`      | `espnow_rx_init`、`espnow_rx_task`                                   |
| I2C     | `core/radio/i2c_master.h`     | `i2c_master_init`、`i2c_master_task`                                 |
| 数据      | `core/data/data_process.h`    | `data_process_init/task/get_latest`                                 |
| 存储      | `core/storage/spiffs_store.h` | `spiffs_store_init`                                                 |
| 告警      | `core/alert/alert.h`          | `alert_init/raise/clear/is_active`、`alert_task`                     |
| 命令      | `core/cmd/cmd_handler.h`      | `cmd_handler_init/dispatch`                                         |
| 显示      | `core/display/display_lvgl.h` | `display_lvgl_init`                                                 |
| 按键      | `core/ctrl/key_ctrl.h`        | `key_ctrl_init`、`key_ctrl_task`                                     |
| 电源      | `core/ctrl/power.h`           | `power_pm_init/power_init`                                          |
| CLI     | `utils/console_cli.h`         | `console_cli_init`                                                  |

