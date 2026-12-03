#include "protocol.h"
#include <string.h>

SensorData_t g_sensor_data;
bool g_sensor_data_ready = false;
DeviceStatus_t g_device_status;
volatile bool g_device_status_ready = false;
ThresholdAck_t g_threshold_ack;
volatile bool g_threshold_ack_ready = false;

typedef enum {
    STATE_WAIT_HEADER1,
    STATE_WAIT_HEADER2,
    STATE_WAIT_LEN,
    STATE_WAIT_CMD,
    STATE_WAIT_DATA,
    STATE_WAIT_CHECKSUM
} ParseState_t;

static ParseState_t parse_state = STATE_WAIT_HEADER1;
static uint8_t parse_cmd = 0;
static uint8_t parse_len = 0;
static uint8_t parse_idx = 0;
static uint8_t parse_buf[64];
static uint8_t parse_checksum = 0;

static uint8_t xor_checksum(const uint8_t *data, uint8_t len)
{
    uint8_t cs = 0;
    for (uint8_t i = 0; i < len; i++) {
        cs ^= data[i];
    }
    return cs;
}

void protocol_init(void)
{
    parse_state = STATE_WAIT_HEADER1;
    memset(&g_sensor_data, 0, sizeof(g_sensor_data));
    g_sensor_data_ready = false;
    g_device_status_ready = false;
    g_threshold_ack_ready = false;
}

bool protocol_parse_byte(uint8_t byte, SensorData_t *data)
{
    switch (parse_state) {
        case STATE_WAIT_HEADER1:
            if (byte == FRAME_HEADER_1) {
                parse_state = STATE_WAIT_HEADER2;
                parse_checksum = byte;
            }
            break;

        case STATE_WAIT_HEADER2:
            if (byte == FRAME_HEADER_2) {
                parse_state = STATE_WAIT_LEN;
                parse_checksum ^= byte;
            } else {
                parse_state = STATE_WAIT_HEADER1;
            }
            break;

        case STATE_WAIT_LEN:
            parse_len = byte;
            parse_checksum ^= byte;
            parse_idx = 0;
            if (parse_len > sizeof(parse_buf)) {
                parse_state = STATE_WAIT_HEADER1;
            } else {
                parse_state = STATE_WAIT_CMD;
            }
            break;

        case STATE_WAIT_CMD:
            parse_cmd = byte;
            parse_checksum ^= byte;
            if (parse_len > 4) {
                parse_state = STATE_WAIT_DATA;
            } else {
                parse_state = STATE_WAIT_CHECKSUM;
            }
            break;

        case STATE_WAIT_DATA:
            if (parse_idx < sizeof(parse_buf)) {
                parse_buf[parse_idx] = byte;
                parse_checksum ^= byte;
            }
            parse_idx++;
            if (parse_idx >= (parse_len - 4)) {
                parse_state = STATE_WAIT_CHECKSUM;
            }
            break;

        case STATE_WAIT_CHECKSUM:
            if (byte == parse_checksum) {
                uint8_t data_len = parse_len >= 4 ? (uint8_t)(parse_len - 4) : 0;
                if (parse_cmd == CMD_SENSOR_DATA && data && data_len == 22) {
                    data->temperature = (int16_t)((parse_buf[0] << 8) | parse_buf[1]);
                    data->humidity = (uint16_t)((parse_buf[2] << 8) | parse_buf[3]);
                    data->pressure = (uint16_t)((parse_buf[4] << 8) | parse_buf[5]);
                    data->eco2 = (uint16_t)((parse_buf[6] << 8) | parse_buf[7]);
                    data->tvoc = (uint16_t)((parse_buf[8] << 8) | parse_buf[9]);
                    data->lux = (uint16_t)((parse_buf[10] << 8) | parse_buf[11]);
                    data->wind = (uint16_t)((parse_buf[12] << 8) | parse_buf[13]);
                    data->latitude = (int32_t)((parse_buf[14] << 24) | (parse_buf[15] << 16) |
                                              (parse_buf[16] << 8) | parse_buf[17]);
                    data->longitude = (int32_t)((parse_buf[18] << 24) | (parse_buf[19] << 16) |
                                               (parse_buf[20] << 8) | parse_buf[21]);
                    parse_state = STATE_WAIT_HEADER1;
                    return true;
                } else if (parse_cmd == CMD_DEVICE_STATUS && data_len == 2) {
                    g_device_status.device_id = parse_buf[0];
                    g_device_status.state = parse_buf[1] ? 1 : 0;
                    g_device_status_ready = true;
                } else if (parse_cmd == CMD_THRESHOLD_ACK && data_len == 4) {
                    g_threshold_ack.sensor_id = parse_buf[0];
                    g_threshold_ack.status = parse_buf[1];
                    g_threshold_ack.enabled = parse_buf[2];
                    g_threshold_ack.action_id = parse_buf[3];
                    g_threshold_ack_ready = true;
                }
            }
            parse_state = STATE_WAIT_HEADER1;
            break;

        default:
            parse_state = STATE_WAIT_HEADER1;
            break;
    }
    return false;
}

void protocol_build_sensor_frame(uint8_t *buf, uint16_t *len, const SensorData_t *data)
{
    uint8_t payload[22];
    payload[0] = (data->temperature >> 8) & 0xFF;
    payload[1] = data->temperature & 0xFF;
    payload[2] = (data->humidity >> 8) & 0xFF;
    payload[3] = data->humidity & 0xFF;
    payload[4] = (data->pressure >> 8) & 0xFF;
    payload[5] = data->pressure & 0xFF;
    payload[6] = (data->eco2 >> 8) & 0xFF;
    payload[7] = data->eco2 & 0xFF;
    payload[8] = (data->tvoc >> 8) & 0xFF;
    payload[9] = data->tvoc & 0xFF;
    payload[10] = (data->lux >> 8) & 0xFF;
    payload[11] = data->lux & 0xFF;
    payload[12] = (data->wind >> 8) & 0xFF;
    payload[13] = data->wind & 0xFF;
    payload[14] = (data->latitude >> 24) & 0xFF;
    payload[15] = (data->latitude >> 16) & 0xFF;
    payload[16] = (data->latitude >> 8) & 0xFF;
    payload[17] = data->latitude & 0xFF;
    payload[18] = (data->longitude >> 24) & 0xFF;
    payload[19] = (data->longitude >> 16) & 0xFF;
    payload[20] = (data->longitude >> 8) & 0xFF;
    payload[21] = data->longitude & 0xFF;

    uint8_t total_len = 4 + 22;
    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = CMD_SENSOR_DATA;
    memcpy(&buf[4], payload, 22);

    buf[4 + 22] = xor_checksum(buf, total_len);
    *len = 4 + 22 + 1;
}

void protocol_build_control_frame(uint8_t *buf, uint16_t *len, const GpioControl_t *ctrl)
{
    uint8_t payload[3];
    payload[0] = ctrl->gpio_group;
    payload[1] = ctrl->gpio_pin;
    payload[2] = ctrl->action;

    uint8_t total_len = 4 + 3;
    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = CMD_GPIO_CONTROL;
    memcpy(&buf[4], payload, 3);

    buf[4 + 3] = xor_checksum(buf, total_len);
    *len = 4 + 3 + 1;
}

void protocol_build_system_ctrl_frame(uint8_t *buf, uint16_t *len, uint8_t ctrl_type)
{
    uint8_t total_len = 4 + 1;  // len + cmd + 1 data byte

    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = CMD_SYSTEM_CTRL;
    buf[4] = ctrl_type;

    buf[total_len] = xor_checksum(buf, total_len);
    *len = total_len + 1;
}

void protocol_build_display_frame(uint8_t *buf, uint16_t *len, const char *text)
{
    uint16_t text_len = (uint16_t)strlen(text);
    if (text_len > 240) text_len = 240;  // 截断过长文本

    uint8_t total_len = 4 + text_len;  // len + cmd + text data

    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = CMD_DISPLAY_TEXT;
    memcpy(&buf[4], text, text_len);

    buf[total_len] = xor_checksum(buf, total_len);
    *len = total_len + 1;
}

void protocol_build_ai_status_frame(uint8_t *buf, uint16_t *len, uint8_t status, uint8_t risk_level)
{
    uint8_t total_len = 4 + 2;  // len + cmd + 2 data bytes

    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = CMD_AI_STATUS;
    buf[4] = status;
    buf[5] = risk_level;

    buf[total_len] = xor_checksum(buf, total_len);
    *len = total_len + 1;
}

void protocol_build_ai_analysis_frame(uint8_t *buf, uint16_t *len,
                                       uint8_t seq, uint8_t total,
                                       const uint8_t *data, uint8_t data_len)
{
    if (data_len > 240) data_len = 240;  // max payload

    uint8_t total_len = 4 + 2 + data_len;  // len + cmd + seq + total + data

    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = CMD_AI_ANALYSIS;
    buf[4] = seq;
    buf[5] = total;
    memcpy(&buf[6], data, data_len);

    buf[total_len] = xor_checksum(buf, total_len);
    *len = total_len + 1;
}

void protocol_build_time_sync_frame(uint8_t *buf, uint16_t *len, uint32_t unix_time)
{
    uint8_t total_len = 4 + 4;

    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = CMD_TIME_SYNC;
    buf[4] = (unix_time >> 24) & 0xFF;
    buf[5] = (unix_time >> 16) & 0xFF;
    buf[6] = (unix_time >> 8) & 0xFF;
    buf[7] = unix_time & 0xFF;

    buf[total_len] = xor_checksum(buf, total_len);
    *len = total_len + 1;
}

void protocol_build_threshold_config_frame(uint8_t *buf, uint16_t *len,
                                           uint8_t sensor_id, uint8_t enabled,
                                           int32_t min_x100, int32_t max_x100,
                                           uint8_t action_id)
{
    uint8_t total_len = 4 + 11;

    buf[0] = FRAME_HEADER_1;
    buf[1] = FRAME_HEADER_2;
    buf[2] = total_len;
    buf[3] = CMD_THRESHOLD_CONFIG;
    buf[4] = sensor_id;
    buf[5] = enabled ? 1 : 0;
    buf[6] = (min_x100 >> 24) & 0xFF;
    buf[7] = (min_x100 >> 16) & 0xFF;
    buf[8] = (min_x100 >> 8) & 0xFF;
    buf[9] = min_x100 & 0xFF;
    buf[10] = (max_x100 >> 24) & 0xFF;
    buf[11] = (max_x100 >> 16) & 0xFF;
    buf[12] = (max_x100 >> 8) & 0xFF;
    buf[13] = max_x100 & 0xFF;
    buf[14] = action_id;

    buf[total_len] = xor_checksum(buf, total_len);
    *len = total_len + 1;
}
