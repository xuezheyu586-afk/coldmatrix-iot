# ColdMatrix 智能冷库环境监测与控制平台

**基于 STM32F103ZET6 与 ESP32-S3 的物联网项目，集成环境采集、电脑/手机网页控制、串口屏显示、语音交互和云端 AI 环境分析。**

ColdMatrix is an IoT cold-storage monitoring and control prototype built with STM32F103ZET6, ESP32-S3, a Python web gateway, ASRPRO voice interaction, and cloud-based AI analysis.

本仓库包含嵌入式固件、电脑网关、网页界面和语音工程。功能说明根据源码整理；存在代码实现不代表已经完成实物验收，当前项目以原型展示、联调和继续开发为主。

## 项目功能

| 功能 | 当前代码实现 |
| --- | --- |
| 环境监测 | 温度、湿度、气压、eCO2、TVOC、光照、风速及 GPS 经纬度 |
| 双主控协作 | STM32 负责采集、显示、执行；ESP32-S3 负责联网、串口桥接和云端请求 |
| 网页控制台 | Python 网关提供电脑/手机共用界面、实时事件、连接管理及配置 |
| 六路输出 | 照明、制冷、制热、通风、压缩、加湿的 GPIO 控制和状态回执 |
| 阈值联动 | 网关经 ESP32 向 STM32 下发七类阈值，由 STM32 判定和执行 |
| 语音交互 | ASRPRO 查询、播报环境数据，发起控制或 AI 分析请求 |
| AI 分析 | PC 或 ESP32 调用 DeepSeek 云端接口；网页提供人工、AI 待确认和 AI 自动控制模式 |
| 时间与定位 | ESP32 网络校时并同步给 STM32，网页从内置城市表匹配最近城市 |

AI 模型运行在云端。ESP32 发起网络请求，不在芯片上运行 DeepSeek 模型。

## 系统架构

```mermaid
flowchart TD
    Sensors["环境传感器与 GPS"] --> STM["STM32F103ZET6"]
    STM --> Outputs["六路 GPIO 输出"]
    STM --> Screen["TJC 串口屏"]
    STM <-->|"UART 115200"| ESP["ESP32-S3"]
    Voice["ASRPRO"] <-->|"UART 9600"| ESP
    ESP <-->|"TCP 与 HTTP"| PC["Python 网关"]
    Browser["电脑与手机浏览器"] <-->|"HTTP 与实时事件"| PC
    Direct["ESP32 直连网页"] <-->|"HTTP"| ESP
    ESP <-->|"HTTPS"| AI["DeepSeek 云端接口"]
    PC <-->|"HTTPS"| AI
```

STM32 每约 1 秒发送环境数据、每约 2 秒报告六路输出状态。PC 接收消息后更新网页；控制和阈值配置通过 STM32 回执确认。回执表示固件已处理并设置输出，不是继电器触点或压缩机运行的物理反馈。

## 目录说明

本分支已展开 `PC_Control/`、`esp32-bridge/` 和 `docs/`。STM32 与语音工程仍完整保存在 `ColdMatrix-GitHub-Ready.zip` 的 `smart-cold-storage/stm32/` 与 `smart-cold-storage/语音/` 中。使用这些工程前，仅将对应目录解压到仓库根目录，保留当前 `PC_Control/` 中的维护版本。下表同时列出已展开目录和归档内工程布局。

| 路径 | 用途 |
| --- | --- |
| `esp32-bridge/` | ESP-IDF 工程、网络服务、语音桥接与 AI 请求 |
| `esp32-bridge/main/` | ESP32 主要 C 源码及协议定义 |
| `stm32/111.ioc` | STM32CubeMX 配置，目标 STM32F103ZET6 |
| `stm32/MDK-ARM/111.uvprojx` | Keil 工程入口 |
| `stm32/Core/` | 主程序和 HAL 初始化代码 |
| `stm32/mylib/` | 传感器、GPS、TJC 屏幕和串口通信代码 |
| `stm32/Drivers/` | 随工程保留的 STM32 HAL 与 CMSIS 依赖 |
| `PC_Control/advanced_pc_control.py` | Python 网关入口，只使用标准库 |
| `PC_Control/web/` | 控制台及 PWA 相关文件 |
| `PC_Control/test_gateway.py` | 原工程提供的模拟 ESP32 集成测试 |
| `语音/语音收发.hd` | 天问 Block 语音工程 |
| `docs/` | 接线、协议、当前限制和整理记录 |

## 快速开始

### 1. 开发环境

| 子项目 | 工程文件记录的环境 |
| --- | --- |
| ESP32 | ESP-IDF；随附 `sdkconfig` 标注 **5.1.2**，目标 **esp32s3** |
| STM32 | Keil MDK，ARM Compiler 5；设备包 `Keil.STM32F1xx_DFP.2.4.0` |
| 电脑网关 | Python **3.10 或以上**，无需额外 pip 依赖 |
| 语音模块 | 能打开 `.hd` 工程的天问 Block 环境 |

本次未重新编译两套固件。ESP32 Flash 大小、串口号及开发板配置需按实物核对。

### 2. 配置与编译 ESP32

在仓库根目录用 PowerShell 执行：

```powershell
Copy-Item esp32-bridge/main/wifi_config.example.h esp32-bridge/main/wifi_config.h
```

编辑新生成的 `wifi_config.h`，填写 Wi-Fi 名称和密码。该文件已加入 `.gitignore`，不要上传。Linux/macOS 可使用相应的 `cp` 命令。

在已启用 ESP-IDF 的终端中执行：

```text
cd esp32-bridge
idf.py build
idf.py -p COM5 flash monitor
```

`COM5` 为示例，请替换为实际端口。项目已配置 ESP32-S3；USB Serial/JTAG 用于日志，UART0 连接 STM32。联网后，从日志读取 ESP32 IP。

### 3. 编译与烧录 STM32

1. 用 Keil 打开 `stm32/MDK-ARM/111.uvprojx`。
2. 核对 STM32F103ZE 目标、ARM Compiler 5 和设备包。
3. 按 [接线说明](docs/HARDWARE.md) 核对连接，再编译、烧录。

工程保留原来的 `111` 名称，以保留项目内部相对路径。

### 4. 启动电脑/手机控制台

首次在根目录复制三份配置：

```powershell
Copy-Item PC_Control/gateway_config.example.json PC_Control/gateway_config.json
Copy-Item PC_Control/thresholds_config.example.json PC_Control/thresholds_config.json
Copy-Item PC_Control/ai_config.example.json PC_Control/ai_config.json
```

**阈值示例保留原工程内容，并非已验证的冷库运行参数。** 其中温度动作 ID `1` 对应 PF1 照明，湿度动作 ID `2` 对应 PF2 制冷。连接真实执行设备前，应根据 [输出映射](docs/HARDWARE.md) 调整阈值与动作。网关连接后会自动下发阈值。

双击 `PC_Control/run_advanced_control.bat`，或执行：

```text
python PC_Control/advanced_pc_control.py
```

打开 `http://127.0.0.1:8765/`，填写 ESP32 IP、HTTP 端口 `80`、TCP 端口 `8288`，然后连接。

手机与电脑、ESP32 接入同一局域网，打开启动窗口打印的手机地址。若 Windows 防火墙阻止访问，可查看并以管理员身份运行 `PC_Control/allow_mobile_access.bat`，它为同一子网开放 TCP 8765。

普通局域网 HTTP 可使用控制页面。PWA 安装、Service Worker 和网页语音识别受浏览器及安全上下文限制；包含 PWA 文件不代表所有手机在普通 HTTP 下都能安装或启用语音。

### 5. 配置 AI 分析

在网页 AI 区域输入自己的 DeepSeek API 密钥并应用。PC 在进程内存保存密钥，ESP32 保存到 NVS；PC 也可读取环境变量 `DEEPSEEK_API_KEY`。基础监测与手动控制不要求 AI 密钥。

源码当前模型字符串为 `deepseek-v4-flash`，分别在 `PC_Control/advanced_pc_control.py` 和 `esp32-bridge/main/deepseek.h` 中。这是随附代码配置，本次未验证外部模型可用性，也未调用云端服务。

## 验证

在仓库根目录运行原有网关集成测试：

```text
python -m unittest discover -s PC_Control -p "test_*.py" -v
```

测试使用本地模拟 ESP32，覆盖连接、分段 TCP 回执、设备控制、七项阈值同步、AI 成功/失败处理和历史记录，不需要真实设备或 API 密钥。本次结果见 [验证记录](docs/VALIDATION.md)。

2026-12-03 维护补充了请求体校验和回归测试，具体改动与验证范围见 [维护记录](docs/MAINTENANCE_2026-12-03.md)。原压缩包保留为历史快照；网关后续修改以展开源码为准。

## 当前边界

- 通信为局域网 HTTP/TCP，未实现用户登录和接口鉴权，未配置公网服务。
- 阈值保存在 PC 文件，并在连接后下发到 STM32 内存；当前 STM32 阈值没有掉电保存。
- 阈值逻辑把低于下限和高于上限映射到同一动作，尚无制热/制冷方向区分、回差或压缩机启停保护，详见 [当前限制](docs/KNOWN_LIMITATIONS.md)。
- eCO2 是气体驱动提供的等效 CO2 值；光照、风速采用工程内转换公式，需实物标定。
- 未附原理图、PCB、TJC 独立界面工程、实测数据或竞赛证书，不据此宣称工业验收或医疗冷链合规。

## 项目信息与第三方代码

项目名称与结构按提供的智能冷库工程整理。作者分工、实测效果和获奖情况可在确认后补充。

第三方代码保留原有版权和许可证，见 [第三方说明](THIRD_PARTY_NOTICES.md)。本次整理没有为项目自有代码新增开源许可证。
