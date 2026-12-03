#include "asrpro.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "protocol.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include <stdio.h>

static const char *TAG = "asrpro";
static uint8_t rx_buf[256];

void asrpro_init(void)
{
    const uart_config_t uart_config = {
        .baud_rate = ASRPRO_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_APB,
    };

    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_2, 256, 256, 10, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_2, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_2, ASRPRO_TX_PIN, ASRPRO_RX_PIN,
                                  UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    ESP_LOGI(TAG, "ASRPRO initialized: UART2, TX=%d, RX=%d, baud=%d",
             ASRPRO_TX_PIN, ASRPRO_RX_PIN, ASRPRO_BAUD_RATE);
}

static uint8_t xor_checksum(const uint8_t *data, uint8_t len)
{
    uint8_t cs = 0;
    for (uint8_t i = 0; i < len; i++) {
        cs ^= data[i];
    }
    return cs;
}

void asrpro_send_tts(const char *text)
{
    size_t text_len = strlen(text);
    if (text_len == 0) {
        ESP_LOGW(TAG, "Text empty");
        return;
    }
    if (text_len > 240) {
        ESP_LOGW(TAG, "Text too long: %d bytes (max 240), truncating", text_len);
        text_len = 240;
    }

    uint8_t frame[256];
    uint8_t idx = 0;

    frame[idx++] = 0xAA;
    frame[idx++] = 0x55;
    frame[idx++] = (uint8_t)text_len;
    frame[idx++] = CMD_TTS_TEXT;
    memcpy(&frame[idx], text, text_len);
    idx += text_len;
    frame[idx] = xor_checksum(&frame[2], (uint8_t)(text_len + 2));
    idx++;

    uart_write_bytes(UART_NUM_2, frame, idx);
    ESP_LOGI(TAG, "TTS sent: %d bytes", text_len);
}

bool asrpro_read_query(VoiceQuery_t *query)
{
    typedef enum { S_H1, S_H2, S_LEN, S_CMD, S_DATA, S_CS } ParseState_t;
    static ParseState_t state = S_H1;
    static uint8_t cmd, len, idx, checksum;
    static uint8_t data[32];

    int length = uart_read_bytes(UART_NUM_2, rx_buf, sizeof(rx_buf), pdMS_TO_TICKS(10));
    if (length <= 0) return false;

    ESP_LOGI(TAG, "Received %d bytes from ASRPRO", length);

    for (int i = 0; i < length; i++) {
        uint8_t byte = rx_buf[i];
        ESP_LOGI(TAG, "Byte[%d] = 0x%02X", i, byte);

        switch (state) {
            case S_H1:
                if (byte == 0xAA) { state = S_H2; }
                break;
            case S_H2:
                if (byte == 0x55) { checksum = 0; state = S_LEN; }
                else state = S_H1;
                break;
            case S_LEN:
                len = byte; checksum ^= byte; idx = 0;
                state = (len <= sizeof(data)) ? S_CMD : S_H1;
                break;
            case S_CMD:
                cmd = byte; checksum ^= byte;
                state = len > 0 ? S_DATA : S_CS;
                break;
            case S_DATA:
                data[idx++] = byte; checksum ^= byte;
                if (idx >= len) state = S_CS;
                break;
            case S_CS:
                if (byte == checksum && cmd == CMD_VOICE_QUERY && len >= 1) {
                    query->query_type = data[0];
                    ESP_LOGI(TAG, "Voice query parsed: type=0x%02X", data[0]);
                    state = S_H1;
                    return true;
                }
                ESP_LOGW(TAG, "Checksum mismatch: expected=0x%02X, got=0x%02X", checksum, byte);
                state = S_H1;
                break;
        }
    }
    return false;
}

void asrpro_send_sensor_data(uint8_t query_type, const void *sensor_data)
{
    const SensorData_t *data = (const SensorData_t *)sensor_data;
    char text[128];

    switch (query_type) {
        case QUERY_TEMPERATURE:
            snprintf(text, sizeof(text), "\xe5\xbd\x93\xe5\x89\x8d\xe6\xb8\xa9\xe5\xba\xa6%.1f\xe5\xba\xa6", data->temperature / 100.0);
            break;
        case QUERY_HUMIDITY:
            snprintf(text, sizeof(text), "\xe5\xbd\x93\xe5\x89\x8d\xe6\xb9\xbf\xe5\xba\xa6%.1f%%", data->humidity / 100.0);
            break;
        case QUERY_CO2:
            snprintf(text, sizeof(text), "\xe4\xba\x8c\xe6\xb0\xa7\xe5\x8c\x96\xe7\xa2\xb3\xe6\xb5\x93\xe5\xba\xa6%dppm", data->eco2);
            break;
        case QUERY_PRESSURE:
            snprintf(text, sizeof(text), "\xe6\xb0\x94\xe5\x8e\x8b%.0f\xe7\x99\xbe\xe5\xb8\x95", (double)data->pressure);
            break;
        case QUERY_LIGHT:
            snprintf(text, sizeof(text), "\xe5\x85\x89\xe7\x85\xa7\xe5\xbc\xba\xe5\xba\xa6%d\xe5\x8b\x92\xe5\x85\x8b\xe6\x96\xaf", data->lux);
            break;
        case QUERY_ALL:
            snprintf(text, sizeof(text), "\xe6\xb8\xa9\xe5\xba\xa6%.1f\xe5\xba\xa6\xef\xbc\x8c\xe6\xb9\xbf\xe5\xba\xa6%.1f%%\xef\xbc\x8c\xe4\xba\x8c\xe6\xb0\xa7\xe5\x8c\x96\xe7\xa2\xb3%dppm\xef\xbc\x8c\xe6\xb0\x94\xe5\x8e\x8b%.0f\xe7\x99\xbe\xe5\xb8\x95",
                     data->temperature / 100.0, data->humidity / 100.0,
                     data->eco2, (double)data->pressure);
            break;
        default:
            return;
    }

    asrpro_send_tts(text);
}

void asrpro_send_ctrl_notification(uint8_t ctrl_code)
{
    uint8_t frame[6];
    frame[0] = 0xAA;
    frame[1] = 0x55;
    frame[2] = 0x01;
    frame[3] = CMD_VOICE_QUERY;
    frame[4] = ctrl_code;
    frame[5] = 0x01 ^ CMD_VOICE_QUERY ^ ctrl_code;
    uart_write_bytes(UART_NUM_2, frame, sizeof(frame));
    ESP_LOGI(TAG, "Ctrl notification sent to ASRPRO: 0x%02X", ctrl_code);
}
