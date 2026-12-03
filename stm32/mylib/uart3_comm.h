#ifndef __UART3_COMM_H
#define __UART3_COMM_H

#include "stm32f1xx_hal.h"
#include <stdint.h>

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

#define AI_STATUS_IDLE       0
#define AI_STATUS_ANALYZING  1
#define AI_STATUS_PENDING    2
#define AI_STATUS_ERROR      3

typedef struct {
    int16_t temperature;
    uint16_t humidity;
    uint16_t pressure;
    uint16_t eco2;
    uint16_t tvoc;
    uint16_t lux;
    uint16_t wind;
    int32_t latitude;
    int32_t longitude;
} SensorFrame_t;

typedef struct {
    uint8_t gpio_group;
    uint8_t gpio_pin;
    uint8_t action;
} GpioFrame_t;

typedef struct {
    uint8_t sensor_id;
    uint8_t alarm;
    uint8_t action_id;
    int32_t value_x100;
} ThresholdEventFrame_t;

typedef struct {
    uint8_t sensor_id;
    uint8_t enabled;
    int32_t min_x100;
    int32_t max_x100;
    uint8_t action_id;
} ThresholdConfigFrame_t;

typedef struct {
    uint8_t status;
    uint8_t risk_level;
    uint8_t reserved[2];
} AIStatusFrame_t;

void UART3_Comm_Init(void);
void UART3_SendSensorData(const SensorFrame_t *data);
void UART3_SendDeviceStatus(uint8_t device_id, uint8_t state);
void UART3_SendThresholdAck(uint8_t sensor_id, uint8_t status,
                            uint8_t enabled, uint8_t action_id);
void UART3_ProcessReceived(void);
void UART3_RxIrqHandler(void);
uint8_t UART3_TimeIsValid(void);
void UART3_GetClockText(char *date_buf, char *time_buf);
uint8_t UART3_GetAIAnalysis(char *buf, uint16_t buf_size);
uint8_t UART3_GetDisplayText(char *buf, uint16_t buf_size);

void UART3_OnThresholdEvent(const ThresholdEventFrame_t *event);
void UART3_OnThresholdConfig(const ThresholdConfigFrame_t *config);

extern volatile uint8_t uart3_rx_flag;
extern GpioFrame_t uart3_rx_ctrl;
extern volatile uint8_t uart3_threshold_pending;
extern ThresholdEventFrame_t uart3_threshold_event;
extern volatile uint8_t uart3_threshold_config_pending;
extern ThresholdConfigFrame_t uart3_threshold_config;
extern volatile uint8_t uart3_ai_status_pending;
extern AIStatusFrame_t uart3_ai_status;
extern volatile uint8_t uart3_sys_ctrl_pending;
extern volatile uint8_t uart3_sys_ctrl_type;
extern volatile uint8_t uart3_disp_text_pending;
extern char uart3_disp_text_buf[256];
extern volatile uint8_t uart3_data_received;

#endif
