# ESP32-S3 一主二从传感器网关

一块 **S3 主机** + 两块 **S3 从机**，无任何接线，通过 2.4GHz ESP-NOW 通信。

- **hub（主机）**：CO5300 460×460 QSPI 屏 + CST820 触摸 + LVGL 9，
  负责显示、MQTT 上报、SMTP 邮件告警、Wi-Fi 维护。
- **node（从机）**：按角色采集传感器并周期上报。两个角色：
  - **ENV**：AHT20 温湿度（I2C0）+ VEML7700 光照（I2C1，各自独立总线）
  - **POWER**：DC01 PM2.5 + LTC4150 电量

> 硬件平台统一为 **ESP32-S3**，不再维护 ESP32-C3。

---

## 0. 新同学三步走

机器上只需要装两样东西：**Git for Windows** 和 **Python 3.11**
（安装 Python 时务必勾选 `Add python.exe to PATH`）。

```bat
git clone <仓库地址>
cd highLevelProject
tools\setup.bat        :: 首次约 10-20 分钟，只跑一次
tools\build_all.bat
```

`setup.bat` 会自动完成：下载 ESP-IDF v5.5.6 → 安装编译工具链 → 建好 Python 虚拟环境。

> - 工具链默认装在 `%USERPROFILE%\.espressif`（约 2GB，每台机器装一次）。
> - 换 ESP-IDF 版本时，同时改 `tools/setup.bat` 的 `IDF_VER` 和
>   `firmware/cmake/idf_version_check.cmake` 的 `IDF_VERSION_REQUIRED`。
> - `esp-idf/` 由 `setup.bat` 下载，**不进仓库**；版本不符时 CMake 直接报错。

---

## 1. 目录结构

```
highLevelProject/
├── firmware/
│   ├── components/                 # 主从共享
│   │   ├── espnow_protocol/        # 帧定义 + CRC + 编解码（唯一来源）
│   │   └── espnow_link/            # 通用 ESP-NOW 链路 + 按键/LED
│   ├── hub/                        # 主机固件
│   │   ├── components/
│   │   │   └── esp_lcd_touch_cst820/
│   │   ├── main/
│   │   │   ├── comm/               # 主机 ESP-NOW 接收 + ingress
│   │   │   ├── core/               # 入口 / IPC / 数据处理 / 告警 / ui_api
│   │   │   ├── drivers/
│   │   │   │   ├── display/        # CO5300 + CST820 + LVGL 适配
│   │   │   │   ├── net/            # Wi-Fi / MQTT / SMTP
│   │   │   │   └── monitor/        # 任务看门狗
│   │   │   ├── ui/                 # SquareLine 生成的 Home / Setting
│   │   │   └── config/             # app_config.h / pinmap.h
│   │   ├── partitions.csv          # 3MB app + 64KB coredump
│   │   └── sdkconfig.defaults
│   ├── node/                       # 从机固件（同一工程，两种角色）
│   │   ├── components/
│   │   │   ├── sensors/            # 聚合：按角色调度，不含具体驱动
│   │   │   ├── sensor_aht20/       # AHT20（独占 I2C0）
│   │   │   ├── sensor_veml7700/    # VEML7700（独占 I2C1）
│   │   │   ├── sensor_pm25/        # DC01 PM2.5
│   │   │   ├── sensor_power/       # LTC4150
│   │   │   └── sensor_template/    # 自己写驱动的模板
│   │   ├── main/
│   │   ├── partitions.csv          # 2MB app
│   │   └── sdkconfig.defaults
│   └── cmake/
│       └── idf_version_check.cmake
├── hardware/
│   ├── pcb/
│   └── enclosure/
├── docs/meetings/                  # 会议资料与架构文档
├── tools/                          # env / setup / build_all / flash / idf_cmd
├── esp-idf/                        # 自动下载，不进仓库
├── .gitignore
└── README.md
```

---

## 2. 角色与硬件

| 设备 | 角色 | 编号 | 传感器 | 屏 / 网络 |
|---|---|---|---|---|
| `firmware/hub` | 主机 | — | 无 | CO5300 460×460 + CST820 + Wi-Fi/MQTT/SMTP |
| `firmware/node` (ENV) | 环境从机 | 1 | AHT20（I2C0）、VEML7700（I2C1） | — |
| `firmware/node` (POWER) | 电力从机 | 2 | DC01 PM2.5、LTC4150 | — |

> AHT20 和 VEML7700 **各用一路独立 I2C**，不共用总线，方便分开接线和更换。
> 默认 AHT20：I2C0 / SDA 41 / SCL 42；VEML7700：I2C1 / SDA 38 / SCL 39。

> **POWER 节点 LTC4150**：`INT` → GPIO6、`POL` → GPIO7、`CLR` → GPIO5。
> INT 是锁存输出，驱动每次中断后会把 CLR 拉低 25µs 清除，所以不需要把 CLR 和 INT 短接。
> 如果模块已经短接了 CLR-INT，把 Kconfig 的 `SENSOR_LTC_CLR_GPIO` 改成 `-1`。

> **当前没有屏幕**：`firmware/hub/main/config/app_config.h` 里 `DISPLAY_ENABLE=0`，
> 主机不初始化 LCD/触摸，只做 ESP-NOW 接收 + 串口打印收到的数据。
> 接上 CO5300 屏后把它改成 1 即可启用显示。

- 主机管脚集中在 [`firmware/hub/main/config/pinmap.h`](firmware/hub/main/config/pinmap.h)：
  LCD QSPI、触摸 I2C1、状态灯、告警输出。
- 从机管脚集中在 `idf.py menuconfig` → `ESP-NOW 从机配置`，也可直接改
  [`firmware/node/sdkconfig.defaults`](firmware/node/sdkconfig.defaults)。

编号 1~8 用于主机区分来源；两块从机要设成不同编号。

---

## 3. 通信协议

唯一来源：[`firmware/components/espnow_protocol/include/espnow_protocol.h`](firmware/components/espnow_protocol/include/espnow_protocol.h)。
**任何一侧改协议都必须改这个文件，禁止另写结构体。**

帧结构（约 66 字节，ESP-NOW 上限 250）：

| 偏移 | 字段 | 长度 | 说明 |
|---|---|---|---|
| 0 | magic | 1 | `0xE5` |
| 1 | ver | 1 | `2` |
| 2 | type | 1 | TELEMETRY / CMD / ACK / HEARTBEAT |
| 3 | node_id | 1 | 1 ~ 8 |
| 4 | role | 1 | ENV(1) / POWER(2) |
| 5 | seq | 2 | 小端 |
| 7 | len | 1 | payload 有效字节数 |
| 8 | payload | ≤56 | 见下 |
| — | crc16 | 2 | CRC-16/CCITT-FALSE，覆盖前面全部字节 |

载荷：

| 类型 | 字段 |
|---|---|
| ENV 遥测 | `temp_c_x100 (i16)`、`humi_rh_x100 (u16)`、`lux (u16)` |
| POWER 遥测 | `pm25_ugm3 (u16)`、`charge_uah (i32)`、`current_ma_x10 (i16)`、`flags (u16)` |
| CMD / ACK | `cmd (u8)`、`arg / status (i32)` |

命令字：`SET_INTERVAL(0x01)`、`REBOOT(0x02)`。

- 从机周期广播遥测；主机收到后按 `(node_id, seq)` 处理。
- 主机可广播或单播 CMD；从机回 ACK。
- 源 MAC 不放在帧里，由 ESP-NOW 的 `src_addr` 提供。

> **信道固定为 1**（`ESPNOW_CHANNEL`）。主从必须一致。
> 主机默认 `NET_ENABLE=0`（`app_config.h`），不连路由器、不启 MQTT，只跑 ESP-NOW + 屏幕。
> 如果要启用网络，把 `NET_ENABLE` 改成 1，并且**把路由器固定到 1 信道**，
> 否则主机的射频会跟随 AP 切信道，从机还在 1 信道，双方收不到。

---

## 4. 第三方依赖（构建时自动下载）

| 工程 | 依赖 | 声明位置 |
|---|---|---|
| hub | `esp_lvgl_adapter 0.4.*`、`lvgl >=9`、`esp_lcd_co5300 2.0.*` | `firmware/hub/main/idf_component.yml` |
| node | `aht20 ^2.0.0`、`i2c_bus ^1` | `firmware/node/components/sensor_aht20/idf_component.yml` |
| node | `esp_veml7700 ^1.2.7`、`i2c_bus ^1` | `firmware/node/components/sensor_veml7700/idf_component.yml` |

- `managed_components/` 由构建生成，**不提交**。
- `dependencies.lock` **要提交**，用来锁死版本。
- 组件仓库：<https://components.espressif.com>

---

## 5. 编译与烧录

```bat
tools\build_all.bat            :: 编译 hub + node
tools\build_all.bat hub        :: 只编主机（日常增量编译用这个）
tools\build_all.bat node       :: 只编从机
tools\flash.bat hub  COM5      :: 主机
tools\flash.bat node COM6      :: 从机
```

`idf.py build` 本身是增量的（ninja + ccache），只重编改动过的文件。
**不要随手 `idf.py fullclean`**，也不要删除 `build/`，否则下次会全量重编。
只有改 `sdkconfig.defaults` / `partitions.csv` 时才需要删 `sdkconfig`。

两块从机烧同一套固件，只是配置不同：

```bat
cd firmware\node
idf.py menuconfig     :: ESP-NOW 从机配置 → 角色 / 编号
idf.py build
```

或者直接改 `firmware/node/sdkconfig.defaults`：

```ini
# 环境节点
CONFIG_NODE_ROLE_ENV=y
CONFIG_NODE_DEVICE_ID=1

# 电力节点
CONFIG_NODE_ROLE_POWER=y
CONFIG_NODE_DEVICE_ID=2
```

> 改完 `sdkconfig.defaults` 或 `partitions.csv` 后，必须删除该工程的 `sdkconfig`
> （或 `idf.py fullclean`），否则旧配置不会更新。

### merged.bin

`build_all.bat` 编译后自动 `idf.py merge-bin`，每个工程生成 `build/merged.bin`，
可在 **0x0** 一次写入。单独 `idf.py build` 不会合并，需要再跑
`idf.py merge-bin -o merged.bin`。

---

## 6. 分区表

| 工程 | Flash | app | 额外 |
|---|---|---|---|
| hub | 4 MB | **3 MB** | `coredump` 64 KB @ 0x310000 |
| node | 4 MB | **2 MB** | — |

主机带 LVGL 和字体，3 MB 留足余量；从机只有 ESP-NOW + 传感器，2 MB 足够。

主机 `sdkconfig.defaults` 启用了 PSRAM（`SPIRAM_MODE_OCT`）。如果启动日志报
PSRAM 初始化失败，把 `CONFIG_SPIRAM_MODE_OCT` 改成 `CONFIG_SPIRAM_MODE_QUAD`。

---

## 7. 预期日志

主机：

```
I (xxx) app_main: == ESP32 gateway boot ==
I (xxx) espnow_link: ESP-NOW ready (proto v2, channel=1)
I (xxx) app_main: == tasks created: espnow, dproc (network disabled) ==
```

收到从机数据后，主机串口会打印（`data_proc` 标签）：

```
I (xxx) data_proc: [ENV] node=1 seq=5 temp=25.30 C humi=55.20 %RH lux=320
I (xxx) data_proc: [POWER] node=2 seq=3 pm25=0 ug/m3 charge=-0.171 mAh current=-40.0 mA
```

主机还会按节点跟踪在线状态（`node_monitor` 标签），超过 10 秒收不到某节点就判离线：

```
I (xxx) node_monitor: [ONLINE]  node 1 (ENV) mac=7c:0c:5f:59:aa:70
I (xxx) node_monitor: [ONLINE]  node 2 (POWER) mac=...
W (xxx) node_monitor: [OFFLINE] node 2 (POWER) mac=...
I (xxx) node_monitor: [STATUS] node 1 (ENV): ONLINE
I (xxx) node_monitor: [STATUS] node 2 (POWER): OFFLINE
```

`[ONLINE]`/`[OFFLINE]` 在状态变化时打印；`[STATUS]` 每 10 秒打印一次在线汇总。

环境从机：

```
I (xxx) node: node starting: id=1 role=1
I (xxx) sensor_aht20: AHT20 ready: I2C0 SDA=41 SCL=42 addr=0x38
I (xxx) sensor_veml: VEML7700 ready: I2C1 SDA=38 SCL=39 addr=0x10
```

电力从机：

```
I (xxx) node: node starting: id=2 role=2
I (xxx) sensor_pm25: DC01 ready: UART1 TX=17 RX=18 baud=9600
I (xxx) sensor_power: LTC4150 ready: INT=6 POL=7 CLR=5, 5859 pulses/Ah
```

---

## 8. 自己写传感器驱动

模板在 [`firmware/node/components/sensor_template/`](firmware/node/components/sensor_template/)，
按它的 `README.md` 五步操作。

硬规则：

- ESP-IDF 只扫描 `components/` 的**下一层**，驱动必须是直接子目录。
- 组件名 = 目录名，别和仓库里的组件重名。
- 驱动不引用 ESP-NOW / `node_id` / 上报逻辑。
- 只在 `.c` 里用到的依赖写 `PRIV_REQUIRES`。
- I2C/SPI 传输是阻塞的，不要放在中断或 ESP-NOW 回调里。

当前四个驱动各自是独立组件：

```
firmware/node/components/
├── sensor_aht20/     # AHT20（I2C0）
├── sensor_veml7700/  # VEML7700（I2C1）
├── sensor_pm25/      # DC01（UART1）
├── sensor_power/     # LTC4150（GPIO）
└── sensors/          # 只有聚合：sensors_init() / sensors_read()
```

`sensors` 的 `CMakeLists.txt` 通过
`PRIV_REQUIRES sensor_aht20 sensor_veml7700 sensor_pm25 sensor_power`
调用它们；`main` 只依赖 `sensors`，不直接依赖任何驱动。

---

## 9. 常见问题

| 现象 | 排查 |
|---|---|
| 屏幕不亮 | 检查 `pinmap.h` 的 QSPI 管脚、PSRAM 模式、`DISPLAY_ENABLE` |
| 主机收不到从机 | 确认同一信道（1）、协议版本一致、从机 `CONFIG_NODE_DEVICE_ID` 唯一 |
| 两块从机被认成同一个 | 检查各自的角色和编号是否不同 |
| 从机没数据 | 看从机串口是否打印传感器就绪；检查 Kconfig 管脚 |
| `main_task: Returned from app_main()` 是不是挂了 | 不是。只结束 main_task，`espnow_link_task` / `data_process_task` 仍在运行 |
| 启动提示 flash 16384k 与 binary 4096k 不一致 | 板子实际 16MB，当前按 4MB 配置；不影响使用，要用满改 `CONFIG_ESPTOOLPY_FLASHSIZE_16MB` |
| 主机没有 Wi-Fi / MQTT 日志 | `app_config.h` 的 `NET_ENABLE` 默认是 0（刻意关闭） |
| MQTT 连不上 | `NET_ENABLE=1` 后，把 `MQTT_BROKER_URI` 从占位符改成实际地址 |
| 主从收不到 | 主从信道必须都是 1；启用了 Wi-Fi 时路由器也要固定在 1 信道 |
| 改配置不生效 | 删除该工程的 `sdkconfig` 后重新构建 |
| ESP-IDF 版本不符 | 按提示确认 `IDF_PATH`，或删除 `.setup_done` 重跑 `tools\setup.bat` |

---

## 10. 待办

1. 主机 Home 页目前是 SquareLine 静态 demo，尚未接 `ui_api_get_snapshot()` 刷新。
2. MQTT / SMTP / Wi-Fi 凭据移到 Kconfig + NVS，去掉 `app_config.h` 里的占位符。
3. 主机 UI 按两块从机的角色分别显示（环境 / 电力）。
4. 硬件文件放入 `hardware/pcb` 与 `hardware/enclosure`。
