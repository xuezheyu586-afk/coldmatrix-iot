# ASRPRO 天问Block 配置说明

## 功能概述

ASRPRO模块通过语音识别用户指令，向ESP32-S3发送查询请求，接收传感器数据后通过TTS播报。

## 天问Block项目配置

### 1. 创建新项目

1. 打开天问Block IDE
2. 选择 ASRPRO 开发板
3. 创建新项目

### 2. 添加语音识别关键词

在"语音识别"模块中添加以下关键词组：

**组1 - 查询指令：**
- "温度" (ID: 1)
- "湿度" (ID: 2)
- "二氧化碳" (ID: 3)
- "气压" (ID: 4)
- "光照" (ID: 5)
- "风速" (ID: 6)
- "全部数据" (ID: 7)

### 3. 变量定义

```
变量 state = 0          // 协议解析状态
变量 dataLen = 0        // 数据长度
变量 cmdByte = 0        // 命令字
变量 dataBuffer = ""    // 数据缓冲区
变量 checksum = 0       // 校验和
变量 isSpeaking = 0     // 是否正在播报
```

### 4. 主程序

```
【当启动时】
├── 串口初始化 (波特率: 9600)
├── 语音识别初始化
├── 音量设置 (8)
└── 循环
    └── 延时 (10毫秒)
```

### 5. 语音识别事件处理

```
【当识别到语音时 - 识别结果为 result】
├── 如果 isSpeaking == 1 则
│   └── 返回 (忽略，正在播报中)
├── 设置 isSpeaking = 1
├── 如果 result == "温度" 则
│   └── 调用 发送查询(0x01)
├── 否则如果 result == "湿度" 则
│   └── 调用 发送查询(0x02)
├── 否则如果 result == "二氧化碳" 则
│   └── 调用 发送查询(0x03)
├── 否则如果 result == "气压" 则
│   └── 调用 发送查询(0x04)
├── 否则如果 result == "光照" 则
│   └── 调用 发送查询(0x05)
├── 否则如果 result == "风速" 则
│   └── 调用 发送查询(0x06)
├── 否则如果 result == "全部数据" 则
│   └── 调用 发送查询(0x07)
└── 延时 (100毫秒)
```

### 6. 发送查询函数

```
【自定义函数: 发送查询(queryType)】
├── 变量 len = 1
├── 变量 cmd = 0x10
├── 变量 cs = len XOR cmd XOR queryType
├── 串口发送字节(0xAA)
├── 串口发送字节(0x55)
├── 串口发送字节(len)
├── 串口发送字节(cmd)
├── 串口发送字节(queryType)
└── 串口发送字节(cs)
```

### 7. 串口接收事件处理

```
【当串口接收到字节 byte 时】
├── 如果 state == 0 则  // 等待帧头1
│   └── 如果 byte == 0xAA 则
│       ├── checksum = byte
│       └── state = 1
├── 否则如果 state == 1 则  // 等待帧头2
│   ├── 如果 byte == 0x55 则
│   │   ├── checksum = checksum XOR byte
│   │   └── state = 2
│   └── 否则
│       └── state = 0
├── 否则如果 state == 2 则  // 读取长度
│   ├── dataLen = byte
│   ├── checksum = checksum XOR byte
│   └── state = 3
├── 否则如果 state == 3 则  // 读取命令字
│   ├── cmdByte = byte
│   ├── checksum = checksum XOR byte
│   ├── dataBuffer = ""
│   ├── 如果 dataLen > 0 则
│   │   └── state = 4
│   └── 否则
│       └── state = 5
├── 否则如果 state == 4 则  // 读取数据
│   ├── dataBuffer = dataBuffer + 字符(byte)
│   ├── checksum = checksum XOR byte
│   └── 如果 长度(dataBuffer) >= dataLen 则
│       └── state = 5
└── 否则如果 state == 5 则  // 验证校验和
    ├── 如果 byte == checksum 则
    │   └── 调用 处理接收到的数据()
    └── state = 0
```

### 8. 处理接收到的数据函数

```
【自定义函数: 处理接收到的数据()】
├── 如果 cmdByte == 0x01 则  // TTS播放命令
│   ├── TTS合成播放(dataBuffer)
│   └── 设置 isSpeaking = 0
└── 否则
    └── 设置 isSpeaking = 0
```

## 硬件连接

```
ESP32-S3              ASRPRO
────────              ──────
GPIO11 (TX) ────────→ RXD (P0)
GPIO12 (RX) ←──────── TXD (P1)
GND        ────────── GND

ASRPRO额外连接:
- 麦克风 → ASRPRO MIC引脚
- 喇叭   → ASRPRO SPK引脚
```

## 通信协议

### ASRPRO → ESP32-S3（查询命令）

```
帧格式: AA 55 + 长度 + 命令字 + 数据 + 校验和

示例 - 查询温度:
AA 55 01 10 01 XX
其中 XX = 01 XOR 10 XOR 01 = 10
```

### ESP32-S3 → ASRPRO（TTS响应）

```
帧格式: AA 55 + 长度 + 0x01 + 文本数据 + 校验和

示例 - "当前温度25.6度":
AA 55 0F 01 [GBK编码的文本] XX
```

## 测试步骤

1. **单独测试ASRPRO**
   - 对着麦克风说"温度"
   - 检查串口是否有数据发出

2. **测试ESP32-S3接收**
   - 监听ESP32日志
   - 验证收到查询命令

3. **测试TTS播报**
   - 验证ASRPRO收到响应后播报语音

4. **端到端测试**
   - 说"现在温度多少"
   - 验证语音播报"当前温度XX度"

## 常见问题

1. **语音识别不灵敏**
   - 检查麦克风连接
   - 调整识别灵敏度

2. **TTS播报乱码**
   - 确认编码格式（GBK）
   - 检查串口波特率

3. **无响应**
   - 检查接线
   - 确认协议格式正确
