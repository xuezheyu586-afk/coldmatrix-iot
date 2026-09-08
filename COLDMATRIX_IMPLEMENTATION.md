# ColdMatrix 实现说明

完整介绍与启动步骤见 [README](README.md)。本文件已按当前源码修正原说明。

- STM32 负责采集、六路输出、TJC 显示和运行时阈值判断。
- ESP32-S3 负责 UART 桥接、Wi-Fi、HTTP/TCP、ASRPRO 及 DeepSeek 云端请求。
- PC 网关提供统一网页，默认地址为 `http://127.0.0.1:8765/`；手机通过电脑局域网地址访问。
- 阈值通过 PC HTTP → ESP32 TCP → STM32 UART 配置，由 STM32 回执确认；当前 ESP32 代码没有把阈值持久化到 NVS。
- 设备状态是固件回执，不是负载物理反馈。
- 固件输出不纳入仓库，需在本地重新编译。

详细资料：

- [硬件接线](docs/HARDWARE.md)
- [通信协议](docs/PROTOCOL.md)
- [当前限制](docs/KNOWN_LIMITATIONS.md)
- [整理记录](docs/IMPORT_NOTES.md)
- [验证记录](docs/VALIDATION.md)
