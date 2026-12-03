# 通信协议与入口

## STM32 ↔ ESP32

```text
AA 55 LEN CMD PAYLOAD XOR
```

| 字段 | 字节数 | 说明 |
| --- | --- | --- |
| 帧头 | 2 | `0xAA 0x55` |
| LEN | 1 | 校验字节前的字节数，即 `4 + PAYLOAD长度` |
| CMD | 1 | 命令类型 |
| PAYLOAD | 可变 | 多字节整数按高字节在前发送 |
| XOR | 1 | 前面全部字节逐字节异或 |

遥测负载 22 字节，`LEN=26`，完整帧 27 字节。网络时间戳不在这 22 字节中，ESP32 另行获取并通过 `0x04` 同步给 STM32。

| 命令 | 值 | 方向 | 用途 |
| --- | --- | --- | --- |
| `CMD_SENSOR_DATA` | `0x01` | STM32 → ESP32 | 环境遥测 |
| `CMD_GPIO_CONTROL` | `0x02` | ESP32 → STM32 | 低层 GPIO 操作 |
| `CMD_THRESHOLD_EVENT` | `0x03` | ESP32 → STM32 | 兼容阈值事件入口，STM32 默认回调仍为空实现 |
| `CMD_TIME_SYNC` | `0x04` | ESP32 → STM32 | 时间同步 |
| `CMD_AI_STATUS` | `0x05` | ESP32 → STM32 | AI 状态与风险等级 |
| `CMD_AI_ANALYSIS` | `0x06` | ESP32 → STM32 | 分段数据；当前也以空数据形式发心跳 |
| `CMD_SYSTEM_CTRL` | `0x07` | ESP32 → STM32 | 六路设备语义控制 |
| `CMD_DISPLAY_TEXT` | `0x08` | ESP32 → STM32 | 显示文本 |
| `CMD_THRESHOLD_CONFIG` | `0x09` | ESP32 → STM32 | 阈值、使能状态和动作 ID |
| `CMD_DEVICE_STATUS` | `0x0A` | STM32 → ESP32 | 输出状态 |
| `CMD_THRESHOLD_ACK` | `0x0B` | STM32 → ESP32 | 阈值回执 |

以 `esp32-bridge/main/protocol.c/.h` 和 `stm32/mylib/uart3_comm.c/.h` 为准。

| 遥测字段顺序 | 字节数 | 换算 |
| --- | --- | --- |
| 温度 | 2，有符号 | ÷ 100，°C |
| 湿度 | 2，无符号 | ÷ 100，%RH |
| 气压 | 2，无符号 | hPa |
| eCO2 | 2，无符号 | ppm |
| TVOC | 2，无符号 | ppb |
| 光照 | 2，无符号 | Lux |
| 风速 | 2，无符号 | ÷ 1000，m/s |
| 纬度 | 4，有符号 | ÷ 10000 |
| 经度 | 4，有符号 | ÷ 10000 |

阈值上下限统一放大 100 倍发送，STM32 通过 `SensorValueX100()` 统一单位。

## TCP 与 HTTP

PC ↔ ESP32 的 TCP 默认端口为 **8288**，使用换行分隔文本。设备控制示例 `CMD:DEVICE,1,1`，状态示例 `DEVICE:1:ON`，阈值前缀 `CFG:THRESH,`，确认示例 `THRESH:temperature:OK`。完整字段见 `tcp_server.c` 和 Python 网关发送/解析函数。

| 服务 | 端口 | 当前代码中的接口 |
| --- | --- | --- |
| PC 网关 | 8765 | `GET /api/state`、`GET /api/events`、`POST /api/connect`、`POST /api/disconnect`、`POST /api/device`、`POST /api/thresholds`、`POST /api/send` |
| PC AI | 8765 | `POST /api/ai/config`、`POST /api/ai/key`、`POST /api/ai/analyze`、`POST /api/ai/confirm`、`POST /api/ai/reject` |
| ESP32 | 80 | `GET /`、`GET /api/data`、`POST /api/control`、`POST /api/deepseek`、`POST /api/deepseek/config` |

原说明中的 ESP32 `/api/thresholds` 和 PC `/api/commands` 未在当前源码注册。七项阈值配置实际走 PC HTTP → ESP32 TCP → STM32 UART。
