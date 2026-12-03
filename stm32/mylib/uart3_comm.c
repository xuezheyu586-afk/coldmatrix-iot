#include "uart3_comm.h"
#include "usart.h"
#include <stdio.h>
#include <string.h>

#define CHINA_UTC_OFFSET_SECONDS (8UL * 3600UL)

volatile uint8_t uart3_rx_flag;
GpioFrame_t uart3_rx_ctrl;
volatile uint8_t uart3_threshold_pending;
ThresholdEventFrame_t uart3_threshold_event;
volatile uint8_t uart3_threshold_config_pending;
ThresholdConfigFrame_t uart3_threshold_config;
volatile uint8_t uart3_ai_status_pending;
AIStatusFrame_t uart3_ai_status;
volatile uint8_t uart3_sys_ctrl_pending;
volatile uint8_t uart3_sys_ctrl_type;
volatile uint8_t uart3_disp_text_pending;
char uart3_disp_text_buf[256];
static char ai_analysis_buf[128];
static uint8_t ai_analysis_total;
static uint8_t ai_analysis_next_seq;
static uint16_t ai_analysis_len;
static uint32_t ai_analysis_last_tick;
static volatile uint8_t ai_analysis_ready;
volatile uint8_t uart3_data_received = 0;

static uint8_t rx_byte;
static volatile uint32_t synced_epoch;
static volatile uint32_t synced_tick;
static volatile uint8_t time_valid;

static uint8_t xor_checksum(const uint8_t *data, uint8_t len)
{
    uint8_t cs = 0;
    uint8_t i;
    for (i = 0; i < len; i++) cs ^= data[i];
    return cs;
}

void UART3_Comm_Init(void)
{
    ai_analysis_buf[0] = '\0';
    ai_analysis_total = 0;
    ai_analysis_next_seq = 0;
    ai_analysis_len = 0;
    ai_analysis_ready = 0;
    uart3_sys_ctrl_pending = 0;
    uart3_sys_ctrl_type = 0;
    uart3_threshold_config_pending = 0;
    uart3_disp_text_pending = 0;
    uart3_disp_text_buf[0] = '\0';
    HAL_UART_Receive_IT(&huart3, &rx_byte, 1);
}

void UART3_SendSensorData(const SensorFrame_t *data)
{
    uint8_t buf[27];
    buf[0] = FRAME_HEADER_1; buf[1] = FRAME_HEADER_2; buf[2] = 26; buf[3] = CMD_SENSOR_DATA;
    buf[4] = (data->temperature >> 8) & 0xFF; buf[5] = data->temperature & 0xFF;
    buf[6] = (data->humidity >> 8) & 0xFF; buf[7] = data->humidity & 0xFF;
    buf[8] = (data->pressure >> 8) & 0xFF; buf[9] = data->pressure & 0xFF;
    buf[10] = (data->eco2 >> 8) & 0xFF; buf[11] = data->eco2 & 0xFF;
    buf[12] = (data->tvoc >> 8) & 0xFF; buf[13] = data->tvoc & 0xFF;
    buf[14] = (data->lux >> 8) & 0xFF; buf[15] = data->lux & 0xFF;
    buf[16] = (data->wind >> 8) & 0xFF; buf[17] = data->wind & 0xFF;
    buf[18] = (data->latitude >> 24) & 0xFF; buf[19] = (data->latitude >> 16) & 0xFF;
    buf[20] = (data->latitude >> 8) & 0xFF; buf[21] = data->latitude & 0xFF;
    buf[22] = (data->longitude >> 24) & 0xFF; buf[23] = (data->longitude >> 16) & 0xFF;
    buf[24] = (data->longitude >> 8) & 0xFF; buf[25] = data->longitude & 0xFF;
    buf[26] = xor_checksum(buf, 26);
    HAL_UART_Transmit(&huart3, buf, sizeof(buf), 100);
}

static void send_short_frame(uint8_t cmd, const uint8_t *data, uint8_t data_len)
{
    uint8_t buf[16];
    uint8_t total_len = (uint8_t)(4 + data_len);
    if (data_len > sizeof(buf) - 5) return;
    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = cmd;
    if (data_len > 0) memcpy(&buf[4], data, data_len);
    buf[total_len] = xor_checksum(buf, total_len);
    HAL_UART_Transmit(&huart3, buf, total_len + 1, 100);
}

void UART3_SendDeviceStatus(uint8_t device_id, uint8_t state)
{
    uint8_t data[2] = {device_id, state ? 1 : 0};
    send_short_frame(CMD_DEVICE_STATUS, data, sizeof(data));
}

void UART3_SendThresholdAck(uint8_t sensor_id, uint8_t status,
                            uint8_t enabled, uint8_t action_id)
{
    uint8_t data[4] = {sensor_id, status ? 1 : 0, enabled ? 1 : 0, action_id};
    send_short_frame(CMD_THRESHOLD_ACK, data, sizeof(data));
}

static int32_t read_i32(const uint8_t *p)
{
    return (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                     ((uint32_t)p[2] << 8) | p[3]);
}

static void accept_frame(uint8_t cmd, const uint8_t *data, uint8_t data_len)
{
    uart3_data_received = 1;  /* 任何有效帧都标记为收到数据 */
    if (cmd == CMD_GPIO_CONTROL && data_len == 3) {
        uart3_rx_ctrl.gpio_group = data[0];
        uart3_rx_ctrl.gpio_pin = data[1];
        uart3_rx_ctrl.action = data[2];
        uart3_rx_flag = 1;
    } else if (cmd == CMD_THRESHOLD_EVENT && data_len == 7) {
        uart3_threshold_event.sensor_id = data[0];
        uart3_threshold_event.alarm = data[1];
        uart3_threshold_event.action_id = data[2];
        uart3_threshold_event.value_x100 = read_i32(&data[3]);
        uart3_threshold_pending = 1;
    } else if (cmd == CMD_THRESHOLD_CONFIG && data_len == 11) {
        uart3_threshold_config.sensor_id = data[0];
        uart3_threshold_config.enabled = data[1];
        uart3_threshold_config.min_x100 = read_i32(&data[2]);
        uart3_threshold_config.max_x100 = read_i32(&data[6]);
        uart3_threshold_config.action_id = data[10];
        uart3_threshold_config_pending = 1;
    } else if (cmd == CMD_TIME_SYNC && data_len == 4) {
        synced_epoch = (uint32_t)read_i32(data);
        synced_tick = HAL_GetTick();
        time_valid = 1;
    } else if (cmd == CMD_AI_STATUS && data_len >= 2) {
        uart3_ai_status.status = data[0];
        uart3_ai_status.risk_level = data[1];
        uart3_ai_status.reserved[0] = data_len > 2 ? data[2] : 0;
        uart3_ai_status.reserved[1] = data_len > 3 ? data[3] : 0;
        uart3_ai_status_pending = 1;
    } else if (cmd == CMD_AI_ANALYSIS && data_len >= 2) {
        uint8_t seq = data[0];
        uint8_t total = data[1];
        uint16_t chunk_len = (uint16_t)(data_len - 2);
        uint32_t now = HAL_GetTick();
        if (total == 0 || total > 8 || seq >= total) return;
        if (seq == 0) {
            ai_analysis_len = 0;
            ai_analysis_next_seq = 0;
            ai_analysis_total = total;
            ai_analysis_ready = 0;
        } else if (now - ai_analysis_last_tick > 5000) {
            ai_analysis_next_seq = 0;
            ai_analysis_total = 0;
            return;
        }
        if (seq != ai_analysis_next_seq || total != ai_analysis_total) return;
        if ((uint32_t)ai_analysis_len + chunk_len >= sizeof(ai_analysis_buf)) {
            chunk_len = (uint16_t)(sizeof(ai_analysis_buf) - ai_analysis_len - 1);
        }
        if (chunk_len > 0) {
            memcpy(&ai_analysis_buf[ai_analysis_len], &data[2], chunk_len);
            ai_analysis_len = (uint16_t)(ai_analysis_len + chunk_len);
        }
        ai_analysis_buf[ai_analysis_len] = '\0';
        ai_analysis_next_seq = (uint8_t)(seq + 1);
        ai_analysis_last_tick = now;
        if (ai_analysis_next_seq >= ai_analysis_total) {
            ai_analysis_next_seq = 0;
            ai_analysis_total = 0;
            ai_analysis_ready = 1;
        }
    } else if (cmd == CMD_SYSTEM_CTRL && data_len >= 1) {
        uart3_sys_ctrl_type = data[0];
        uart3_sys_ctrl_pending = 1;
    } else if (cmd == CMD_DISPLAY_TEXT && data_len >= 1) {
        uint16_t copy_len = (uint16_t)(data_len < sizeof(uart3_disp_text_buf) - 1
                                        ? data_len : sizeof(uart3_disp_text_buf) - 1);
        memcpy(uart3_disp_text_buf, data, copy_len);
        uart3_disp_text_buf[copy_len] = '\0';
        uart3_disp_text_pending = 1;
    }
}

static void parse_received_byte(uint8_t byte)
{
    typedef enum {S_H1, S_H2, S_LEN, S_CMD, S_DATA, S_CS} RxState_t;
    static RxState_t state = S_H1;
    static uint8_t cmd, len, idx, checksum;
    static uint8_t data[256];
    switch (state) {
        case S_H1:
            if (byte == FRAME_HEADER_1) {checksum = byte; state = S_H2;}
            break;
        case S_H2:
            if (byte == FRAME_HEADER_2) {checksum ^= byte; state = S_LEN;} else state = S_H1;
            break;
        case S_LEN:
            len = byte; checksum ^= byte; idx = 0;
            state = (len >= 4 && (len - 4) <= sizeof(data)) ? S_CMD : S_H1;
            break;
        case S_CMD:
            cmd = byte; checksum ^= byte;
            state = len > 4 ? S_DATA : S_CS;
            break;
        case S_DATA:
            data[idx++] = byte; checksum ^= byte;
            if (idx >= len - 4) state = S_CS;
            break;
        case S_CS:
            if (byte == checksum) accept_frame(cmd, data, idx);
            state = S_H1;
            break;
        default: state = S_H1; break;
    }
}

__weak void UART3_OnThresholdEvent(const ThresholdEventFrame_t *event)
{
    /* Framework only: implement action_id -> actuator task mapping here later. */
    (void)event;
}

__weak void UART3_OnThresholdConfig(const ThresholdConfigFrame_t *config)
{
    /* Framework only: persist or display threshold policy here later. */
    (void)config;
}

void UART3_ProcessReceived(void)
{
    if (uart3_rx_flag) {
        uint16_t gpio_pin;
        GPIO_TypeDef *gpio_port = GPIOF;
        uart3_rx_flag = 0;
        switch (uart3_rx_ctrl.gpio_pin) {
            case 1: gpio_pin = GPIO_PIN_1; break;
            case 2: gpio_pin = GPIO_PIN_2; break;
            case 3: gpio_pin = GPIO_PIN_3; break;
            case 4: gpio_pin = GPIO_PIN_4; break;
            case 5: gpio_port = GPIOA; gpio_pin = GPIO_PIN_11; break;
            case 6: gpio_port = GPIOA; gpio_pin = GPIO_PIN_12; break;
            default: gpio_pin = 0; break;
        }
        if (gpio_pin) {
            if (uart3_rx_ctrl.action == 0) HAL_GPIO_WritePin(gpio_port, gpio_pin, GPIO_PIN_RESET);
            else if (uart3_rx_ctrl.action == 1) HAL_GPIO_WritePin(gpio_port, gpio_pin, GPIO_PIN_SET);
            else if (uart3_rx_ctrl.action == 2) HAL_GPIO_TogglePin(gpio_port, gpio_pin);
        }
    }
    if (uart3_threshold_pending) {
        ThresholdEventFrame_t event;
        __disable_irq();
        event = uart3_threshold_event;
        uart3_threshold_pending = 0;
        __enable_irq();
        UART3_OnThresholdEvent(&event);
    }
    if (uart3_threshold_config_pending) {
        ThresholdConfigFrame_t config;
        __disable_irq();
        config = uart3_threshold_config;
        uart3_threshold_config_pending = 0;
        __enable_irq();
        UART3_OnThresholdConfig(&config);
    }
}

uint8_t UART3_TimeIsValid(void)
{
    return time_valid;
}

static uint8_t is_leap(uint16_t year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

void UART3_GetClockText(char *date_buf, char *time_buf)
{
    static const uint8_t month_days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    uint32_t local_seconds, days, day_seconds;
    uint16_t year = 1970;
    uint8_t month = 0;
    if (!time_valid) {
        strcpy(date_buf, "----/--/--");
        strcpy(time_buf, "--:--:--");
        return;
    }
    local_seconds = synced_epoch + (HAL_GetTick() - synced_tick) / 1000UL + CHINA_UTC_OFFSET_SECONDS;
    days = local_seconds / 86400UL;
    day_seconds = local_seconds % 86400UL;
    while (days >= (uint32_t)(is_leap(year) ? 366 : 365)) days -= is_leap(year++) ? 366 : 365;
    while (month < 12) {
        uint8_t md = month_days[month] + ((month == 1 && is_leap(year)) ? 1 : 0);
        if (days < md) break;
        days -= md; month++;
    }
    sprintf(date_buf, "%04u/%02u/%02lu", year, month + 1, (unsigned long)days + 1);
    sprintf(time_buf, "%02lu:%02lu:%02lu", (unsigned long)(day_seconds / 3600UL),
            (unsigned long)((day_seconds / 60UL) % 60UL), (unsigned long)(day_seconds % 60UL));
}

void UART3_RxIrqHandler(void)
{
    parse_received_byte(rx_byte);
    HAL_UART_Receive_IT(&huart3, &rx_byte, 1);
}

uint8_t UART3_GetAIAnalysis(char *buf, uint16_t buf_size)
{
    uint16_t i;
    if (buf == NULL || buf_size == 0) return 0;
    __disable_irq();
    if (!ai_analysis_ready) {
        __enable_irq();
        buf[0] = '\0';
        return 0;
    }
    for (i = 0; i + 1 < buf_size && i < sizeof(ai_analysis_buf) - 1; i++) {
        buf[i] = ai_analysis_buf[i];
        if (buf[i] == '\0') break;
    }
    buf[(i < buf_size) ? i : (buf_size - 1)] = '\0';
    __enable_irq();
    return (uint8_t)(buf[0] != '\0');
}

uint8_t UART3_GetDisplayText(char *buf, uint16_t buf_size)
{
    uint16_t i;
    if (buf == NULL || buf_size == 0) return 0;
    __disable_irq();
    if (!uart3_disp_text_pending) {
        __enable_irq();
        buf[0] = '\0';
        return 0;
    }
    for (i = 0; i + 1 < buf_size && i < sizeof(uart3_disp_text_buf) - 1; i++) {
        buf[i] = uart3_disp_text_buf[i];
        if (buf[i] == '\0') break;
    }
    buf[(i < buf_size) ? i : (buf_size - 1)] = '\0';
    uart3_disp_text_pending = 0;
    __enable_irq();
    return (uint8_t)(buf[0] != '\0');
}
