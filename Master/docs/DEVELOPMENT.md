# ESP32 网关 · 开发文档

> 由验证工程 `sample_project` 精简而来，按职责拆成四层：
> **`core/` 主逻辑 · `comm/` ESP-NOW 主从通信 · `ui/` 显示界面 · `drivers/` 驱动与平台能力**。
> 分工推进时各方向只面对自己那一层，跨层统一走 `core/api/ui_api.h`。
> 原始实现说明在 `docs/archive/`（其中记录的是旧目录路径，仅用于追溯完整版细节）。

---

## 1. 快速开始

1. 改 `main/config/app_config.h` 的 `WIFI_SSID` / `WIFI_PASS`。
2. `idf.py set-target esp32s3` → `idf.py build` → `idf.py -p COMx flash monitor`。
3. 没有第二块板子时保持 `ESPNOW_SELF_TEST 1`，主机会每秒注入一条模拟遥测；接上真实从机后置 `0`。
4. 负责界面的一方只需 `main/core/api/ui_api.h` 与 `main/ui/`，不必进 `core/`、`comm/`、`drivers/` 内部。

---

## 2. 职责划分

| 目录 | 职责 | 边界 |
|---|---|---|
| `main/core/` | 主逻辑：入口编排、IPC、数据主链、告警状态、对外接口 | 不写硬件寄存器、帧格式、控件细节 |
| `main/comm/` | ESP-NOW 主从通信：共享帧定义、主机链路、下行统一入口 | 不写业务判断，不碰 LVGL |
| `main/ui/` | 显示界面：两屏构建、周期刷新、事件回调 | 只 include `ui_api.h` + LVGL，不直接引用下层内部头 |
| `main/drivers/` | 驱动与平台能力：屏驱 / 触摸 / 网络客户端 / 看门狗 | 不写业务流程 |
| `main/config/` | 全局配置与管脚定义 | 所有可调参集中于此 |
| `components/` | IDF 组件（CST820 触摸驱动） | 组件目录须在工程根，不挪进 `main/` |

`main/app_main.c` 已移入 `core/app_main.c`：`core/` 现在只放主逻辑，不再混杂通信、界面、驱动文件。

---

## 3. 模块代码位置

### 3.1 `main/core/` —— 主逻辑

| 路径 | 作用 |
|---|---|
| `core/app_main.c` | 入口编排，只创建 3 个任务（mqtt / espnow / dproc） |
| `core/app_ipc.c/.h` | `xQueue_RawData` / `xQueue_MqttTx` / `xEventGroupNet` |
| `core/data_process.c/.h` | 消费队列、缓存最新帧、JSON 组包上行、`data_process_get_latest()` |
| `core/alert.c/.h` | 告警锁存状态（无 LED 任务） |
| `core/api/ui_api.c/.h` | **对外接口**：聚合状态、转发设置、分发事件回调 |

### 3.2 `main/comm/` —— ESP-NOW 主从通信

| 路径 | 作用 |
|---|---|
| `comm/espnow_protocol.h` | **唯一一份**帧格式、`SensorData_t`、帧类型、命令字；主从两端共用 |
| `comm/espnow_link.c/.h` | 主机侧：初始化 esp_now、收遥测、管 peer、下发 CMD |
| `comm/ingress.c/.h` | 下行统一入口 `ingress_push()`，当前只服务 ESP-NOW |
| `comm/sensor_data.h` | 兼容头，指向 `espnow_protocol.h` |

> 从机端是独立工程，直接引用本目录的 `espnow_protocol.h`（`INCLUDE_DIRS` 指到 `main/comm`）。
> 当前工作区未包含从机工程目录，需要时按该头文件新建即可。

### 3.3 `main/ui/` —— 显示界面

| 路径 | 作用 |
|---|---|
| `ui/ui.c` / `ui.h` | `ui_init()` / `ui_destroy()` / `ui_refresh()`，挂 500ms `lv_timer` |
| `ui/ui_events.h` | 三个按钮事件声明 |
| `ui/screens/ui_Home.c/.h` | 主页面：4 个标签显示状态快照 |
| `ui/screens/ui_Setting.c/.h` | 设置页：WiFi 输入 + 3 个动作按钮 |

### 3.4 `main/drivers/` —— 驱动与平台能力

| 路径 | 作用 |
|---|---|
| `drivers/display/display_lvgl.c/.h` | CO5300 + CST820 + LVGL 适配器初始化，内部调 `ui_init()` |
| `drivers/display/co5300_init_cmds.h` | 屏初始化命令表 |
| `drivers/net/wifi_keepalive.c/.h` | WiFi STA 连接 / 重连 / NVS 凭据 |
| `drivers/net/mqtt_comm.c/.h` | MQTT 上行 publish / 下行订阅 |
| `drivers/net/smtp_client.c/.h` | 邮件发送（465 SSL / 587 STARTTLS） |
| `drivers/monitor/wdt_guard.c/.h` | 任务看门狗薄封装 |
| `components/esp_lcd_touch_cst820/` | CST820 触摸驱动（IDF 组件，根目录） |

### 3.5 配置与构建

| 路径 | 作用 |
|---|---|
| `main/config/app_config.h` / `pinmap.h` | 全部可调宏、管脚 |
| `main/CMakeLists.txt` | SRCS 15 个、INCLUDE_DIRS 11 个、REQUIRES 14 个 |
| `main/idf_component.yml` | 托管组件：LVGL / 适配器 / CO5300 |
| `sdkconfig.defaults` | IDF 级配置（分区、Flash、PSRAM、LVGL） |
| `partitions.csv` | 单 app 分区；`nvs` 仍 `0x9000`，凭据不丢 |
| `docs/DEVELOPMENT.md` | 本文 |
| `docs/archive/*.md` | 原验证工程完整说明（旧路径） |

---

## 4. 分层与数据流

```
 [从机端]                              [主机]
 esp_now_send(TELEMETRY) ──空中──>  comm/espnow_link.c  recv_cb
        ↑                                   │ 入队
        │ CMD / ACK                         ▼
        └──────── send(CMD) ──────  espnow_link_task
                                            │ comm/ingress.c
                                            ▼
                                      xQueue_RawData
                                            │
    core/data_process.c ──> xQueue_MqttTx ──> drivers/net/mqtt_comm.c ──> broker
            │ 缓存 s_latest
            ▼
    ┌──── core/api/ui_api.c ────┐ ← 也聚合 WiFi/MQTT/告警/peer 状态
    │ get_snapshot / set_* / register_cb │
    └──────────────┬────────────┘
                   ▼
            ui/  (LVGL，500ms 刷新)
```

---

## 5. UI 接口（`core/api/ui_api.h`）

### 5.1 四条约定

1. UI 侧只 `#include "core/api/ui_api.h"`；不直接 include `core/`、`comm/`、`drivers/` 内部头。
2. 任何 `lv_obj_t` 操作必须在 `esp_lv_adapter_lock()` / `unlock()` 之间。`ui.c` 已挂 500ms `lv_timer`，常规刷新走它即可。
3. `ui_api_register_cb()` 的回调运行在业务任务上下文，只能置脏标志，不能碰 LVGL 对象。
4. 所有 setter 返回 `esp_err_t`，NVS 持久化由接口层负责。

### 5.2 API

| 类别 | 函数 | 说明 |
|---|---|---|
| 读状态 | `ui_api_get_snapshot(ui_status_t *out)` | `wifi_connected` / `mqtt_connected` / `alarm_active` / `has_latest` / `peer_count` / `latest` |
| 订阅 | `ui_api_register_cb(cb, ctx)` | 最多 4 个；`UI_EV_SENSOR / NET / ALARM / PEER` |
| 通知 | `ui_api_notify(ev)` | 业务侧调用 |
| 设置 | `ui_api_set_wifi(ssid, pass)` | 立即连接并写 NVS |
| 设置 | `ui_api_set_mqtt(uri, pub_topic)` | 写 NVS 并重建客户端 |
| 设置 | `ui_api_set_smtp(server, port, user, pass, from, to)` | 固定 465 SSL |
| 设置 | `ui_api_set_threshold(temp_hi, vib_amp)` / `get_threshold()` | 阈值运行期可改 |
| 动作 | `ui_api_send_mail(subject, body)` | `body=NULL` 时自动附最新遥测 |
| 动作 | `ui_api_send_node_cmd(mac, cmd, arg)` | 给从机下发命令，`mac=NULL` 广播 |
| 动作 | `ui_api_clear_alarm()` | 解除告警锁存 |
| 内部 | `ui_api_on_downlink(topic, data, len)` | MQTT 下行转发 |

### 5.3 最小示例

```c
#include "ui.h"
#include "core/api/ui_api.h"

static lv_obj_t *s_label;

void my_screen_init(void) {
    s_label = lv_label_create(lv_screen_active());
    lv_obj_align(s_label, LV_ALIGN_CENTER, 0, 0);
}

void my_screen_refresh(void) {                 /* 放进 ui_refresh() */
    ui_status_t st;
    if (ui_api_get_snapshot(&st) != ESP_OK) return;
    lv_label_set_text_fmt(s_label, "WiFi:%s  T:%.1f  peers:%u",
                          st.wifi_connected ? "OK" : "--",
                          st.has_latest ? (double)st.latest.values[0] : 0.0,
                          (unsigned)st.peer_count);
}
```

### 5.4 现有通知触发点

`core/data_process.c`（新数据）、`drivers/net/wifi_keepalive.c`（连上/断开）、
`core/alert.c`（告警变化）、`comm/espnow_link.c`（peer 变化）。

---

## 6. ESP-NOW 协议

### 6.1 帧结构（`comm/espnow_protocol.h`）

```c
#define ESPNOW_FRAME_MAGIC   0x5AA5
#define ESPNOW_PROTO_VER     1
#define ESPNOW_CHANNEL       1
#define ESPNOW_PAYLOAD_BYTES 64

#pragma pack(push, 1)
typedef struct {
    uint16_t magic;              /* 0x5AA5 */
    uint8_t  ver;                /* 版本不一致直接丢帧 */
    uint8_t  type;               /* TELEMETRY / CMD / ACK */
    uint8_t  len;                /* payload 有效字节数 */
    uint8_t  reserved;
    uint16_t seq;
    uint8_t  src_mac[6];
    espnow_payload_t payload;    /* union: SensorData_t / {cmd,arg} / raw[64] */
} espnow_frame_t;
#pragma pack(pop)
```

`SensorData_t`：`src_mac[6]` + `type` + `seq` + `ts_ms` + `values[4]` + `n_values`，定长、按值经队列传递。

### 6.2 帧类型与命令字

| type | 方向 | payload | 主机侧处理 |
|---|---|---|---|
| `ESPNOW_FRAME_TELEMETRY` (0x01) | 从机 → 主机 | `payload.telemetry` | `ingress_push()` → `data_process` → UI |
| `ESPNOW_FRAME_CMD` (0x10) | 主机 → 从机 | `payload.cmd` | `espnow_link_send_cmd()` |
| `ESPNOW_FRAME_ACK` (0x11) | 从机 → 主机 | `payload.cmd` | 打日志（回包待实现） |

`ESPNOW_CMD_SET_INTERVAL`(0x01, arg=周期ms)、`ESPNOW_CMD_SET_THRESHOLD`(0x02, arg=阈值×100)、`ESPNOW_CMD_REBOOT`(0x03)。

### 6.3 两端共用与联调清单

- 帧格式只在 `comm/espnow_protocol.h` 定义一次，两端 `INCLUDE_DIRS` 指到 `main/comm`，禁止各写一份。
- 两端 `ESPNOW_CHANNEL` 一致；主机先 `wifi_keepalive_init()`（含 `nvs_flash_init` + WiFi 驱动），再 `espnow_link_init()`。
- 主机默认加了广播 peer，可收任意广播帧；单播下发命令前先 `espnow_link_register_peer(mac)`。
- 当前 `encrypt=false` 明文；收不到数据先看串口 `espnow_link` 日志，或打开 `ESPNOW_SELF_TEST 1` 验证下游链路。

---

## 7. 保留的最小功能入口

| 功能 | 触发入口 | 配置位置 |
|---|---|---|
| WiFi | `wifi_keepalive_init()` / `ui_api_set_wifi()` | `app_config.h` 或 NVS `wifi_creds` |
| MQTT 上行 | `data_process` 组 JSON → `mqtt_comm_task` publish | `MQTT_BROKER_URI` / NVS `mqtt_cfg` |
| MQTT 下行 | `mqtt_event_handler` → `ui_api_on_downlink()` | `MQTT_TOPIC_SUB` |
| 邮件 | 设置页 → `ui_api_send_mail()` → `smtp_send_mail()` | `SMTP_*` / NVS `smtp_creds` |
| 屏幕 | `display_lvgl_init()` → `ui_init()` | `DISPLAY_ENABLE` |

---

## 8. 待实现项（源码中 `TODO(T*)`）

| 编号 | 位置 | 内容 |
|---|---|---|
| T3 | `comm/espnow_link.c` | PMK/LMK 加密（当前 `encrypt=false` 明文） |
| T6 | `comm/ingress.h` | 新增第二条下行通道 |
| T7 | `core/data_process.c` / `core/alert.c` / `core/api/ui_api.c` | 阈值判断 + `alert_raise/clear()` |
| T8 | `core/api/ui_api.c` | 解析云端 JSON 并转成 `ui_api_set_*` |
| T9 | `ui/ui.c` | 轮询刷新改事件驱动 |
| T10 / T11 | `ui/screens/ui_Home.c` | 图表/多节点展示、页面跳转 |
| T12 / T13 | `ui/screens/ui_Setting.c` | 补 MQTT/SMTP/阈值/从机命令控件、返回按钮 |

> 编号不连续：T1 / T2 / T4 / T5 原属从机端工程，当前工作区未包含该工程。
> ACK 帧目前只在主机侧打日志，回包处理留待从机端实现。

---

## 9. 相对验证工程的删减

| 删除 | 原因 |
|---|---|
| `console_cli.c/.h` | 调试命令；配置入口已收敛到 `ui_api_set_*()` |
| `ota_update.*` / `ota_pkg.h` + 打包脚本 | 非主线，连带去掉双 OTA 分区 |
| `spiffs_store.*`、`sntp_time.*` | 断网续传未接线；时间戳由 `esp_timer` / 从机提供 |
| `power.*`、`key_ctrl.*`、`cmd_handler.*`、`i2c_master.*` | 非主线 / 通道收敛为 ESP-NOW 一条 |
| `ui_helpers.*`、`ui_comp_hook.c`、SquareLine 元数据 | 界面改为手写 |
| `cd.bin` / `coredump.bin` / 冗余分区表副本 | 构建产物 |

`REQUIRES` 从 21 → 14：移除 `led_strip / spiffs / esp_https_ota / esp_http_client / app_update / console / esp_pm`。

---

## 10. 配置与构建注意

- `partitions.csv` 已改单 app 分区（`nvs / phy_init / factory / coredump`），`nvs` 偏移保持 `0x9000`。改分区表后第一次请 `idf.py fullclean` 再 build。
- `sdkconfig` 是生成产物（`.gitignore`），首次 build 会按 `sdkconfig.defaults` 自动重建。
- 无屏编译：`app_config.h` 把 `DISPLAY_ENABLE` 置 `0`；彻底瘦身时再从 `REQUIRES` 与 `idf_component.yml` 去掉显示组件。
- 凭据均为占位值（`your_ssid` / `smtp.example.com` / 硬编码 broker），接入前替换。

---

## 11. 常见问题

| 现象 | 排查 |
|---|---|
| UI 一直 `waiting for slave data` | `ESPNOW_SELF_TEST` 是否为 1；从机是否上电、信道是否一致 |
| WiFi 起不来 | `app_config.h` 凭据，或用设置页 `ui_api_set_wifi()` 写 NVS |
| MQTT 不 publish | 等 `NET_BIT_CONNECTED`，核对 broker URI |
| 发邮件失败 | `SMTP_*` 占位值；465 SSL 需服务器支持 |
| 编译报找不到 `espnow_protocol.h` | 检查 `INCLUDE_DIRS` 是否含 `comm` |
| 改 `ui_Home.h` 后编译报错 | `ui.h` 必须先 include `lvgl.h` 再 include 各 screen 头 |
| 需要完整验证工程 | 说明见 `docs/archive/`；工程外另有源码备份 |
