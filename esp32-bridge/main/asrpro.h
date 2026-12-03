#ifndef ASRPRO_H
#define ASRPRO_H

#include <stdint.h>
#include <stdbool.h>

// UART2配置 - 连接ASRPRO V2.0
// 按你的要求改为 ESP32-S3 GPIO11 / GPIO12
// ESP32-S3 GPIO11(TX) → ASRPRO RX
// ESP32-S3 GPIO12(RX) ← ASRPRO TX
#define ASRPRO_UART_NUM     2
#define ASRPRO_TX_PIN       11  // ESP32-S3 TX → ASRPRO RX
#define ASRPRO_RX_PIN       12  // ESP32-S3 RX ← ASRPRO TX
#define ASRPRO_BAUD_RATE    9600

// 命令定义
#define CMD_TTS_TEXT        0x01  // TTS播放命令
#define CMD_VOICE_QUERY     0x10  // 语音查询命令
#define CMD_SENSOR_RESPONSE 0x20  // 传感器数据响应

// 语音查询类型
#define QUERY_TEMPERATURE   0x01
#define QUERY_HUMIDITY      0x02
#define QUERY_CO2           0x03
#define QUERY_PRESSURE      0x04
#define QUERY_LIGHT         0x05
#define QUERY_ALL           0x07
#define QUERY_AI_ANALYSIS   0x08  // AI智能分析

// 系统控制命令类型 (0x10-0x1B)
#define CTRL_HEAT_ON        0x10  // 启动制热系统
#define CTRL_HEAT_OFF       0x11  // 关闭制热系统
#define CTRL_COOL_ON        0x12  // 启动制冷系统
#define CTRL_COOL_OFF       0x13  // 关闭制冷系统
#define CTRL_VENT_ON        0x14  // 启动换气系统
#define CTRL_VENT_OFF       0x15  // 关闭换气系统
#define CTRL_LIGHT_ON       0x16  // 启动照明装置
#define CTRL_LIGHT_OFF      0x17  // 关闭照明装置
#define CTRL_COMP_ON        0x18  // 启动压缩机
#define CTRL_COMP_OFF       0x19  // 关闭压缩机
#define CTRL_HUMID_ON       0x1A  // 启动加湿器
#define CTRL_HUMID_OFF      0x1B  // 关闭加湿器

// 判断是否为控制命令
#define IS_CTRL_CMD(type)   ((type) >= 0x10 && (type) <= 0x1B)

typedef struct {
    uint8_t query_type;
} VoiceQuery_t;

void asrpro_init(void);
void asrpro_send_tts(const char *text);
void asrpro_send_sensor_data(uint8_t query_type, const void *sensor_data);
void asrpro_send_ctrl_notification(uint8_t ctrl_code);
bool asrpro_read_query(VoiceQuery_t *query);

#endif
