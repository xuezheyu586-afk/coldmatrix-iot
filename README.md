# 冷矩智控 · ColdMatrix

### 基于 STM32 与 ESP32 的智能冷库环境监测与控制系统

ColdMatrix 是一个面向冷库环境监测与设备控制的物联网项目，采用 **STM32F103ZET6 + ESP32-S3** 双主控架构，集成多参数传感器采集、网页可视化、设备控制、语音交互与 AI 辅助分析。

项目通过 STM32 完成环境数据采集和执行输出，通过 ESP32 实现网络通信与云端服务接入，并提供电脑、手机和本地串口屏等交互方式。

> 当前为原型工程。仓库展示源码实现与系统设计，实际测量精度和设备运行效果需通过硬件联调验证。

## 项目特色

* **双主控分工**：STM32 负责采集与执行，ESP32-S3 负责联网与通信。
* **多参数环境感知**：采集温湿度、气压、eCO2、TVOC、光照、风速及 GPS 位置信息。
* **多端交互**：支持电脑网页、手机网页、TJC 串口屏和 ASRPRO 语音模块。
* **设备状态回传**：控制指令下发后，由 STM32 返回处理结果与输出状态。
* **阈值联动**：通过网页配置环境阈值及对应动作，下发至 STM32 执行。
* **AI 辅助分析**：结合环境数据调用 DeepSeek 云端接口，生成状态分析与建议。
* **轻量电脑网关**：使用 Python 标准库构建，无需安装额外 pip 依赖。

## 系统架构

```mermaid
flowchart TD
    Sensors["环境传感器与 GPS"] --> STM32["STM32F103ZET6"]
    STM32 --> Devices["六路设备控制输出"]
    STM32 --> Screen["TJC 串口屏"]
    STM32 <-->|UART| ESP32["ESP32-S3"]
    Voice["ASRPRO 语音模块"] <-->|UART| ESP32
    ESP32 <-->|HTTP / TCP| Gateway["Python 电脑网关"]
    Browser["电脑 / 手机浏览器"] <-->|HTTP| Gateway
    ESP32 <-->|HTTPS| AI["DeepSeek 云端接口"]
    Gateway <-->|HTTPS| AI
```

### 模块分工

| 模块            | 主要职责                                    |
| ------------- | --------------------------------------- |
| STM32F103ZET6 | 传感器采集、数据处理、阈值判断、GPIO 控制和本地显示            |
| ESP32-S3      | Wi-Fi 接入、串口桥接、HTTP/TCP 服务、网络校时及云端 AI 请求 |
| Python 网关     | 设备连接、数据分发、参数配置、控制确认和 AI 交互              |
| 网页控制台         | 环境数据展示、设备操作、阈值设置和分析结果显示                 |
| ASRPRO        | 语音查询、控制命令输入和语音播报                        |
| TJC 串口屏       | 本地环境数据、设备状态和分析文本显示                      |

## 功能说明

### 环境数据采集

| 参数        | 数据来源或实现方式             |
| --------- | --------------------- |
| 温度、湿度     | DHT11；主循环在读取成功后使用其数据  |
| 气压        | 气压传感器驱动，具体模块型号以实际硬件为准 |
| eCO2、TVOC | CCS811 气体传感器驱动        |
| 光照        | ADC 采集与软件换算           |
| 风速        | ADC 采集与软件换算           |
| 经纬度       | GPS 串口数据解析            |

部分采集数据使用平均滤波处理。STM32 每约 **1 秒**向 ESP32 发送一次环境数据，再由网络服务提供给网页控制台。

其中，eCO2 表示传感器输出的**等效 CO2 值**；光照和风速转换公式需要结合实际传感器进行标定。

### 网页监测与设备控制

电脑网关提供统一网页界面，支持：

* 查看环境参数、设备状态和连接状态。
* 连接、断开及重新连接 ESP32。
* 操作六路设备输出。
* 配置环境阈值及对应动作。
* 查看指令回执、运行日志和 AI 分析结果。

手机与电脑、ESP32 接入同一局域网后，可通过电脑的局域网地址访问控制台。

### 六路执行输出

| 设备 ID | STM32 引脚 | 当前代码中的设备名称 |
| ----- | -------- | ---------- |
| 1     | PF1      | 照明         |
| 2     | PF2      | 制冷         |
| 3     | PF3      | 制热         |
| 4     | PF4      | 通风         |
| 5     | PA11     | 压缩机        |
| 6     | PA12     | 加湿         |

当前代码以高电平表示开启。实际连接继电器或其他驱动板时，需要核对其有效电平。

STM32 执行控制后返回状态，并每约 **2 秒**报告六路输出状态。该回执表示固件已设置输出，不代表已经检测到负载的实际运行情况。

### 阈值联动

支持为七类环境参数配置：

* 是否启用。
* 数值下限与上限。
* 对应的设备动作 ID。

配置链路为：

**网页 → Python 网关 → ESP32 → STM32**

STM32 接收配置并返回确认，在采集循环中执行越限判断。多个阈值映射到同一设备时，代码合并其告警需求。

当前阈值保存在电脑配置文件及 STM32 运行时内存中，STM32 重新上电后需要再次同步。

### 语音交互

ASRPRO 通过串口与 ESP32 通信，可用于：

* 查询温度、湿度等环境数据。
* 播报查询结果。
* 发送设备开关指令。
* 触发 AI 环境分析。

语音工程位于 `语音/语音收发.hd`，配套说明位于 `esp32-bridge/ASRPRO天问Block配置说明.md`。

### AI 辅助分析

系统支持两种请求通道：

| 通道       | 工作方式                       |
| -------- | -------------------------- |
| PC 通道    | Python 网关直接请求 DeepSeek 接口  |
| ESP32 通道 | ESP32 携带环境数据请求 DeepSeek 接口 |

网页提供人工控制、AI 指令待确认和 AI 自动执行等模式，便于进行不同交互方式的联调。

**AI 模型运行在云端，ESP32 负责请求和结果转发。** 未配置 AI 密钥时，仍可使用基础监测与手动控制。

## 技术栈

| 层级       | 技术                               |
| -------- | -------------------------------- |
| STM32 固件 | C、STM32 HAL、STM32CubeMX、Keil MDK |
| ESP32 固件 | C、ESP-IDF、FreeRTOS               |
| 设备通信     | UART、I2C、ADC、GPIO                |
| 网络通信     | Wi-Fi、HTTP、TCP、HTTPS             |
| 电脑网关     | Python 标准库                       |
| 网页界面     | HTML、CSS、JavaScript              |
| 本地交互     | TJC 串口屏、ASRPRO                   |
| 云端分析     | DeepSeek API                     |

## 目录结构

| 路径                                  | 内容                   |
| ----------------------------------- | -------------------- |
| `esp32-bridge/`                     | ESP32-S3 固件工程        |
| `esp32-bridge/main/`                | 网络、串口、协议、语音与 AI 模块   |
| `stm32/Core/`                       | STM32 主程序与外设初始化      |
| `stm32/mylib/`                      | 传感器、屏幕、GPS 和通信驱动     |
| `stm32/Drivers/`                    | STM32 HAL 与 CMSIS 依赖 |
| `stm32/111.ioc`                     | STM32CubeMX 配置       |
| `stm32/MDK-ARM/111.uvprojx`         | Keil 工程入口            |
| `PC_Control/advanced_pc_control.py` | 电脑网关入口               |
| `PC_Control/web/`                   | 网页界面及 PWA 相关文件       |
| `PC_Control/test_gateway.py`        | 网关集成测试               |
| `语音/`                               | ASRPRO 语音工程          |
| `docs/`                             | 硬件、协议及其他说明           |

## 快速开始

以下步骤适用于整理后的完整工程。

### 1. 准备开发环境

| 子项目   | 环境                      |
| ----- | ----------------------- |
| STM32 | Keil MDK、ARM Compiler 5 |
| ESP32 | ESP-IDF；随附配置记录版本为 5.1.2 |
| 电脑网关  | Python 3.10 或以上         |
| 语音工程  | 对应的天问 Block 开发环境        |

STM32 工程记录的设备包为 `Keil.STM32F1xx_DFP.2.4.0`，ESP32 工程目标为 `esp32s3`。

### 2. 配置 Wi-Fi

在项目根目录执行：

```powershell
Copy-Item esp32-bridge/main/wifi_config.example.h esp32-bridge/main/wifi_config.h
```

编辑生成的 `wifi_config.h`：

```c
#define WIFI_SSID       "你的Wi-Fi名称"
#define WIFI_PASSWORD   "你的Wi-Fi密码"
```

`wifi_config.h` 已加入 `.gitignore`，用于保存本地连接参数。

### 3. 编译 ESP32 固件

在 ESP-IDF 终端执行：

```bash
cd esp32-bridge
idf.py build
idf.py -p COM5 flash monitor
```

将 `COM5` 替换为实际端口。联网成功后，从日志中查看 ESP32 的 IP 地址。

项目使用 USB Serial/JTAG 输出日志，UART0 用于 STM32 通信。

### 4. 编译 STM32 固件

使用 Keil 打开：

```text
stm32/MDK-ARM/111.uvprojx
```

核对目标芯片、编译器及硬件连接后，编译并烧录。

STM32 与 ESP32 的串口连接如下：

| 发送端               | 接收端               |
| ----------------- | ----------------- |
| ESP32 GPIO43 / TX | STM32 PD9 / RX    |
| STM32 PD8 / TX    | ESP32 GPIO44 / RX |

波特率为 **115200**，两块主控需要共地。当前 USART3 已重映射到 PD8/PD9。

### 5. 启动电脑控制台

首次运行前，在项目根目录复制配置：

```powershell
Copy-Item PC_Control/gateway_config.example.json PC_Control/gateway_config.json
Copy-Item PC_Control/thresholds_config.example.json PC_Control/thresholds_config.json
Copy-Item PC_Control/ai_config.example.json PC_Control/ai_config.json
```

启动网关：

```bash
python PC_Control/advanced_pc_control.py
```

Windows 也可直接运行：

```text
PC_Control/run_advanced_control.bat
```

浏览器访问：

```text
http://127.0.0.1:8765/
```

输入 ESP32 IP，并使用以下端口：

| 服务         | 默认端口 |
| ---------- | ---- |
| ESP32 HTTP | 80   |
| ESP32 TCP  | 8288 |
| 电脑网页网关     | 8765 |

手机访问启动窗口中显示的电脑局域网地址。

### 6. 配置 AI

在网页 AI 区域填写自己的 DeepSeek API 密钥并应用。

* PC 在进程内存中保存密钥，也支持环境变量 `DEEPSEEK_API_KEY`。
* ESP32 将配置后的密钥保存到 NVS。
* 模型名称分别配置于 `advanced_pc_control.py` 和 `deepseek.h`，使用时需核对接口支持情况。

## 通信协议

STM32 与 ESP32 使用自定义二进制帧：

```text
AA 55 LEN CMD PAYLOAD XOR
```

| 字段        | 含义            |
| --------- | ------------- |
| `AA 55`   | 固定帧头          |
| `LEN`     | 校验字节之前的字节数    |
| `CMD`     | 命令类型          |
| `PAYLOAD` | 数据负载          |
| `XOR`     | 对前面全部字节进行异或校验 |

协议覆盖环境数据、GPIO 控制、时间同步、AI 状态、显示文本、阈值配置及设备回执。

环境遥测负载为 **22 字节**，完整帧为 **27 字节**。多字节整数按高字节在前传输，具体定义见：

* `esp32-bridge/main/protocol.h`
* `esp32-bridge/main/protocol.c`
* `stm32/mylib/uart3_comm.h`
* `stm32/mylib/uart3_comm.c`

## 测试

在项目根目录执行：

```bash
python -m unittest discover -s PC_Control -p test_gateway.py -v
```

原有测试使用本地模拟 ESP32，覆盖设备连接、分段 TCP 回执、设备控制、阈值同步，以及 AI 成功与失败处理。

该电脑端集成测试已在整理过程中通过。测试不调用真实 AI 接口，也不替代固件编译和实物联调。

## 当前限制与后续改进

* **阈值策略**：当前高于上限和低于下限触发同一动作，后续需要加入制冷/制热方向区分、回差和启停保护。
* **配置映射**：原阈值示例存在温度动作对应照明等映射，连接后会自动下发，使用前必须按实际设备核对。
* **运行反馈**：目前回传 GPIO 控制状态，后续可增加负载电流、故障信号等物理反馈。
* **网络访问**：当前面向局域网，尚未实现登录鉴权和公网部署。
* **数据验证**：后续需要补充传感器标定、冷库工况测试和长期运行记录。
* **功能扩展**：可继续完善历史数据存储、趋势分析、分级告警及多节点管理。

## 第三方代码

STM32 HAL、CMSIS 等第三方文件保留原有版权声明及许可证。

项目自有代码的开源许可证尚未指定。

