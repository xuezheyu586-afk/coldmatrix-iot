# 硬件与接线说明

以下连接根据当前源码和 `stm32/111.ioc` 整理，不代替实物接线图。

## 串口连接

| 信号方向 | 发送端 TX | 接收端 RX | 波特率 |
| --- | --- | --- | --- |
| ESP32 → STM32 | GPIO43 / UART0 TX | PD9 / USART3 RX | 115200 |
| STM32 → ESP32 | PD8 / USART3 TX | GPIO44 / UART0 RX | 115200 |
| ESP32 → ASRPRO | GPIO11 / UART2 TX | 模块 RX | 9600 |
| ASRPRO → ESP32 | 模块 TX | GPIO12 / UART2 RX | 9600 |
| STM32 → TJC 屏幕 | PA9 / USART1 TX | 屏幕 RX | 9600 |
| TJC 屏幕 → STM32 | 屏幕 TX | PA10 / USART1 RX | 9600 |
| GPS → STM32 | GPS TX | PA3 / USART2 RX | 9600 |
| STM32 → GPS（若使用） | PA2 / USART2 TX | GPS RX | 9600 |

各模块共地，TX 接对方 RX，电平与模块规格保持一致。USART3 已重映射到 **PD8/PD9**，不要按默认 PB10/PB11 接线。UART0 不用于 ESP32 日志。

## 采集接口

| 接口 | STM32 引脚 | 源码依据 |
| --- | --- | --- |
| I2C1 SCL / SDA | PB6 / PB7 | `i2c.c`，气体和气压驱动使用 `hi2c1` |
| I2C2 SCL / SDA | PB10 / PB11 | CubeMX 保留配置；上述驱动实际使用 I2C1 |
| DHT11 数据 | PB1 | `mylib/dht11.h` |
| 光照 ADC | PA0 / ADC1 通道 0 | `adc.c`、`interrupt.c` |
| 风速 ADC | PA1 / ADC1 通道 1 | `adc.c`、`interrupt.c` |

DHT11 成功读取后覆盖主循环温湿度。`bme280.h` 地址为 `0x76 << 1`，期望芯片 ID 为 `0x58`，实现包含温度和气压校准；实际模块型号待实物确认，不能只凭文件名推定。CCS811 驱动地址为 `0x5A << 1`，输出 eCO2/TVOC。

## 六路输出

| 设备/动作 ID | 引脚 | 网页和主程序中的名称 | 开启电平 |
| --- | --- | --- | --- |
| 1 | PF1 | 照明 / 执行1 | 高 |
| 2 | PF2 | 制冷 / 执行2 | 高 |
| 3 | PF3 | 制热 / 执行3 | 高 |
| 4 | PF4 | 通风 / 执行4 | 高 |
| 5 | PA11 | 压缩 / 执行5 | 高 |
| 6 | PA12 | 加湿 / 执行6 | 高 |

实现依据为 STM32 `Device_SetById()` 和 Python `DEVICES`。GPIO 是逻辑控制信号，不能直接驱动压缩机等负载；实际驱动板的有效电平、供电与保护逻辑需要匹配。

## 原工程阈值配置

`PC_Control/thresholds_config.example.json` 保留了原工程数值与动作：

| 指标 | 原上下限 | 启用 | 动作 ID | 当前映射 |
| --- | --- | --- | --- | --- |
| 温度 | -2～8 °C | 是 | 1 | 照明 |
| 湿度 | 45～75 %RH | 是 | 2 | 制冷 |
| eCO2 | 0～1000 ppm | 是 | 3 | 制热 |
| TVOC | 0～220 ppb | 是 | 4 | 通风 |
| 气压 | 970～1040 hPa | 否 | 5 | 压缩 |
| 光照 | 0～800 Lux | 否 | 6 | 加湿 |
| 风速 | 0～1 m/s | 否 | 6 | 加湿 |

此表描述现有文件，不是推荐策略。Python 内置回退默认值与这个 JSON 也不同，首次运行应明确复制配置并核对。当前逻辑不区分过高与过低，不能只改动作 ID 就得到完整制冷/制热控制。
