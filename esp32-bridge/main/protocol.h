#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdint.h>
#include <stdbool.h>

#define FRAME_HEADER_1       0xAA
#define FRAME_HEADER_2       0x55
#define CMD_SENSOR_DATA      0x01
#define CMD_GPIO_CONTROL     0x02
#define CMD_THRESHOLD_EVENT  0x03
#define CMD_TIME_SYNC        0x04
#define CMD_AI_STATUS        0x05
#define CMD_AI_ANALYSIS      0x06
#define CMD_SYSTEM_CTRL      0x07
#define CMD_DISPLAY_TEXT     0x08
#define CMD_THRESHOLD_CONFIG 0x09
#define CMD_DEVICE_STATUS    0x0A
#define CMD_THRESHOLD_ACK    0x0B

typedef struct {
    int16_t temperature;    // *100
    uint16_t humidity;      // *100
    uint16_t pressure;      // hPa
    uint16_t eco2;          // ppm
    uint16_t tvoc;          // ppb
    uint16_t lux;           // Lux
    uint16_t wind;          // *1000
    int32_t latitude;       // *10000
    int32_t longitude;      // *10000
    uint32_t timestamp;     // Unix seconds
} SensorData_t;

typedef struct {
    uint8_t gpio_group;
    uint8_t gpio_pin;
    uint8_t action;         // 0=LOW, 1=HIGH, 2=TOGGLE
} GpioControl_t;

typedef struct {
    uint8_t device_id;
    uint8_t state;
} DeviceStatus_t;

typedef struct {
    uint8_t sensor_id;
    uint8_t status;
    uint8_t enabled;
    uint8_t action_id;
} ThresholdAck_t;

void protocol_init(void);
bool protocol_parse_byte(uint8_t byte, SensorData_t *data);
void protocol_build_sensor_frame(uint8_t *buf, uint16_t *len, const SensorData_t *data);
void protocol_build_control_frame(uint8_t *buf, uint16_t *len, const GpioControl_t *ctrl);
void protocol_build_system_ctrl_frame(uint8_t *buf, uint16_t *len, uint8_t ctrl_type);
void protocol_build_display_frame(uint8_t *buf, uint16_t *len, const char *text);
void protocol_build_ai_status_frame(uint8_t *buf, uint16_t *len, uint8_t status, uint8_t risk_level);
void protocol_build_ai_analysis_frame(uint8_t *buf, uint16_t *len,
                                      uint8_t seq, uint8_t total,
                                      const uint8_t *data, uint8_t data_len);
void protocol_build_time_sync_frame(uint8_t *buf, uint16_t *len, uint32_t unix_time);
void protocol_build_threshold_config_frame(uint8_t *buf, uint16_t *len,
                                           uint8_t sensor_id, uint8_t enabled,
                                           int32_t min_x100, int32_t max_x100,
                                           uint8_t action_id);

extern SensorData_t g_sensor_data;
extern bool g_sensor_data_ready;
extern DeviceStatus_t g_device_status;
extern volatile bool g_device_status_ready;
extern ThresholdAck_t g_threshold_ack;
extern volatile bool g_threshold_ack_ready;

#endif
