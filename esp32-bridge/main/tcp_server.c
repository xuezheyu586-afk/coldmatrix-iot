#include "tcp_server.h"
#include "deepseek.h"
#include "gb2312_conv.h"
#include "protocol.h"
#include "time_sync.h"
#include "uart_bridge.h"
#include "asrpro.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

static const char *TAG = "tcp_server";
#define TCP_PORT 8288
#define MAX_CLIENTS 4
#define CLIENT_LINE_MAX 768

static int client_fds[MAX_CLIENTS];
static SemaphoreHandle_t client_mutex;
static volatile bool server_running;

static const char *sensor_id_to_key(uint8_t sensor_id)
{
    static const char *keys[] = {
        "unknown", "temperature", "humidity", "eco2", "tvoc", "pressure", "lux", "wind"
    };
    return sensor_id < (sizeof(keys) / sizeof(keys[0])) ? keys[sensor_id] : "unknown";
}

static uint8_t sensor_key_to_id(const char *key)
{
    for (uint8_t i = 1; i <= 7; i++) {
        if (strcmp(key, sensor_id_to_key(i)) == 0) return i;
    }
    return 0;
}

static int32_t value_to_x100(double value)
{
    return (int32_t)(value * 100.0 + (value >= 0 ? 0.5 : -0.5));
}

static uint8_t device_to_system_ctrl(uint8_t device_id, uint8_t on)
{
    static const uint8_t on_codes[6] = {0x16, 0x12, 0x10, 0x14, 0x18, 0x1A};
    static const uint8_t off_codes[6] = {0x17, 0x13, 0x11, 0x15, 0x19, 0x1B};
    if (device_id < 1 || device_id > 6) return 0;
    return on ? on_codes[device_id - 1] : off_codes[device_id - 1];
}

static bool send_all(int fd, const char *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = send(fd, data + sent, len - sent, 0);
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

static void send_client_line(int fd, const char *line)
{
    send_all(fd, line, strlen(line));
}

static void broadcast_line(const char *line)
{
    if (!client_mutex) return;
    xSemaphoreTake(client_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (client_fds[i] >= 0 && !send_all(client_fds[i], line, strlen(line))) {
            ESP_LOGW(TAG, "Client send failed, fd=%d", client_fds[i]);
            close(client_fds[i]);
            client_fds[i] = -1;
        }
    }
    xSemaphoreGive(client_mutex);
}

static bool forward_device_command(uint8_t device_id, uint8_t on)
{
    uint8_t ctrl_code = device_to_system_ctrl(device_id, on);
    if (!ctrl_code) return false;
    uint8_t frame[16];
    uint16_t frame_len;
    protocol_build_system_ctrl_frame(frame, &frame_len, ctrl_code);
    uart_bridge_send(frame, frame_len);
    asrpro_send_ctrl_notification(ctrl_code);
    ESP_LOGI(TAG, "Device command queued for STM32: device=%u state=%u", device_id, on);
    return true;
}

static bool parse_device_command(const char *cmd, uint8_t *device_id, uint8_t *on)
{
    unsigned int parsed_id;
    char state[12];
    if (sscanf(cmd, "DEVICE,%u,%11[^,\r\n]", &parsed_id, state) != 2 ||
        parsed_id < 1 || parsed_id > 6) {
        return false;
    }
    *device_id = (uint8_t)parsed_id;
    *on = (uint8_t)(atoi(state) != 0 || strcasecmp(state, "ON") == 0 ||
                    strcasecmp(state, "TRUE") == 0);
    return true;
}

static bool forward_threshold_config(const char *line)
{
    char key[24];
    int enabled;
    int action;
    double min_value;
    double max_value;
    if (sscanf(line, "THRESH,%23[^,],%d,%lf,%lf,%d",
               key, &enabled, &min_value, &max_value, &action) != 5) {
        return false;
    }
    uint8_t sensor_id = sensor_key_to_id(key);
    if (!sensor_id || min_value >= max_value || action < 1 || action > 6) return false;

    uint8_t frame[24];
    uint16_t frame_len;
    protocol_build_threshold_config_frame(frame, &frame_len, sensor_id, enabled ? 1 : 0,
                                          value_to_x100(min_value), value_to_x100(max_value),
                                          (uint8_t)action);
    uart_bridge_send(frame, frame_len);
    ESP_LOGI(TAG, "Threshold queued for STM32: %s enabled=%d action=%d", key, enabled, action);
    return true;
}

static void send_ai_text_to_stm32(const char *utf8_text)
{
    uint8_t frame[256];
    uint8_t converted[512];
    uint16_t frame_len;
    int converted_len = utf8_to_gb2312(utf8_text, converted, sizeof(converted));
    protocol_build_display_frame(frame, &frame_len,
                                 converted_len > 0 ? (const char *)converted : utf8_text);
    uart_bridge_send(frame, frame_len);
}

static void handle_ai_query(int fd, const char *question)
{
    char *reply = calloc(1, DEEPSEEK_RESP_BUF);
    if (!reply) {
        send_client_line(fd, "AI_ERROR:ESP32 memory allocation failed\n");
        return;
    }

    uint8_t status_frame[16];
    uint16_t status_len;
    protocol_build_ai_status_frame(status_frame, &status_len, 1, 0);
    uart_bridge_send(status_frame, status_len);
    tcp_server_broadcast_ai_status(1, 0);

    bool ok = deepseek_chat(question, &g_sensor_data, reply, DEEPSEEK_RESP_BUF);
    if (ok) {
        send_ai_text_to_stm32(reply);
        tcp_server_broadcast_ai_text(reply);
        protocol_build_ai_status_frame(status_frame, &status_len, 0, 0);
        uart_bridge_send(status_frame, status_len);
        tcp_server_broadcast_ai_status(0, 0);
    } else {
        char error_line[512];
        snprintf(error_line, sizeof(error_line), "AI_ERROR:%s\n", reply[0] ? reply : "DeepSeek request failed");
        send_client_line(fd, error_line);
        protocol_build_ai_status_frame(status_frame, &status_len, 3, 0);
        uart_bridge_send(status_frame, status_len);
        tcp_server_broadcast_ai_status(3, 0);
    }
    free(reply);
}

static void handle_client_line(int fd, char *line)
{
    while (*line == ' ' || *line == '\t') line++;
    if (!line[0]) return;
    ESP_LOGI(TAG, "TCP RX: %.160s", line);

    if (strncmp(line, "CMD:", 4) == 0) {
        const char *cmd = line + 4;
        uint8_t device_id;
        uint8_t device_on;
        if (parse_device_command(cmd, &device_id, &device_on)) {
            if (!forward_device_command(device_id, device_on)) {
                send_client_line(fd, "ERROR:DEVICE_INVALID\n");
            }
            return;
        }
        if (strcmp(cmd, "AI_ANALYZE") == 0) {
            handle_ai_query(fd, "请用100字以内分析当前环境数据，指出异常指标并给出简短建议。");
            return;
        }

        static const struct { const char *name; uint8_t id; uint8_t on; } legacy[] = {
            {"RELAY1_ON", 1, 1}, {"RELAY1_OFF", 1, 0},
            {"RELAY2_ON", 2, 1}, {"RELAY2_OFF", 2, 0},
            {"FAN_ON", 3, 1}, {"FAN_OFF", 3, 0},
            {"LED_ON", 4, 1}, {"LED_OFF", 4, 0},
        };
        for (size_t i = 0; i < sizeof(legacy) / sizeof(legacy[0]); i++) {
            if (strcmp(cmd, legacy[i].name) == 0) {
                forward_device_command(legacy[i].id, legacy[i].on);
                return;
            }
        }
        send_client_line(fd, "ERROR:UNKNOWN_COMMAND\n");
        return;
    }

    if (strncmp(line, "CFG:", 4) == 0) {
        if (!forward_threshold_config(line + 4)) {
            send_client_line(fd, "ERROR:THRESH_INVALID\n");
        }
        return;
    }
    if (strncmp(line, "AI:", 3) == 0) {
        const char *question = line + 3;
        while (*question == ' ') question++;
        if (*question) handle_ai_query(fd, question);
        return;
    }
    if (strncmp(line, "REQ:ENV", 7) == 0) return;
    send_client_line(fd, "ERROR:UNKNOWN_LINE\n");
}

static bool add_client(int fd)
{
    bool added = false;
    xSemaphoreTake(client_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (client_fds[i] < 0) {
            client_fds[i] = fd;
            added = true;
            ESP_LOGI(TAG, "Client connected, fd=%d slot=%d", fd, i);
            break;
        }
    }
    xSemaphoreGive(client_mutex);
    return added;
}

static void remove_client(int fd)
{
    xSemaphoreTake(client_mutex, portMAX_DELAY);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (client_fds[i] == fd) client_fds[i] = -1;
    }
    xSemaphoreGive(client_mutex);
    close(fd);
}

static void handle_client(int fd)
{
    char recv_buf[256];
    char line_buf[CLIENT_LINE_MAX];
    size_t line_len = 0;
    while (server_running) {
        int len = recv(fd, recv_buf, sizeof(recv_buf), 0);
        if (len <= 0) break;
        for (int i = 0; i < len; i++) {
            char c = recv_buf[i];
            if (c == '\r') continue;
            if (c == '\n') {
                line_buf[line_len] = '\0';
                handle_client_line(fd, line_buf);
                line_len = 0;
            } else if (line_len + 1 < sizeof(line_buf)) {
                line_buf[line_len++] = c;
            } else {
                line_len = 0;
                send_client_line(fd, "ERROR:LINE_TOO_LONG\n");
            }
        }
    }
    remove_client(fd);
}

static void client_task(void *arg)
{
    handle_client((int)(intptr_t)arg);
    vTaskDelete(NULL);
}

static void server_task(void *arg)
{
    (void)arg;
    int server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        ESP_LOGE(TAG, "Failed to create server socket");
        vTaskDelete(NULL);
        return;
    }
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    struct sockaddr_in server_addr = {
        .sin_family = AF_INET,
        .sin_addr.s_addr = INADDR_ANY,
        .sin_port = htons(TCP_PORT),
    };
    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0 ||
        listen(server_fd, MAX_CLIENTS) < 0) {
        ESP_LOGE(TAG, "Failed to bind/listen on TCP port %d", TCP_PORT);
        close(server_fd);
        vTaskDelete(NULL);
        return;
    }

    server_running = true;
    ESP_LOGI(TAG, "TCP server started on port %d", TCP_PORT);
    while (server_running) {
        struct sockaddr_in client_addr;
        socklen_t addr_len = sizeof(client_addr);
        int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &addr_len);
        if (client_fd < 0) continue;
        if (!add_client(client_fd)) {
            send_client_line(client_fd, "ERROR:SERVER_FULL\n");
            close(client_fd);
            continue;
        }
        xTaskCreate(client_task, "tcp_client", 6144, (void *)(intptr_t)client_fd, 5, NULL);
    }
    close(server_fd);
    vTaskDelete(NULL);
}

void tcp_server_init(void)
{
    client_mutex = xSemaphoreCreateMutex();
    for (int i = 0; i < MAX_CLIENTS; i++) client_fds[i] = -1;
    xTaskCreate(server_task, "tcp_server", 4096, NULL, 5, NULL);
}

void tcp_server_broadcast_env(const SensorData_t *data)
{
    char msg[320];
    uint32_t timestamp = time_sync_is_ready() ? time_sync_unix() : 0;
    snprintf(msg, sizeof(msg),
        "ENV:T=%.1f;H=%.1f;CO2=%u;VOC=%u;PRESS=%u;LUX=%u;WIND=%.3f;LAT=%.4f;LON=%.4f;TIME=%lu\n",
        data->temperature / 100.0, data->humidity / 100.0, data->eco2, data->tvoc,
        data->pressure, data->lux, data->wind / 1000.0,
        data->latitude / 10000.0, data->longitude / 10000.0,
        (unsigned long)timestamp);
    broadcast_line(msg);
}

void tcp_server_broadcast_ai_text(const char *ai_text)
{
    if (!ai_text || !ai_text[0]) return;
    char safe_text[1024];
    size_t j = 0;
    for (size_t i = 0; ai_text[i] && j + 1 < sizeof(safe_text); i++) {
        char c = ai_text[i];
        if (c == '\n' || c == '\r') {
            if (j > 0 && safe_text[j - 1] != '|') safe_text[j++] = '|';
        } else if (c == ';') {
            safe_text[j++] = ',';
        } else {
            safe_text[j++] = c;
        }
    }
    safe_text[j] = '\0';
    char msg[1152];
    uint32_t now = time_sync_is_ready() ? time_sync_unix() : 0;
    snprintf(msg, sizeof(msg), "AI_TEXT:%lu;%s\n", (unsigned long)now, safe_text);
    broadcast_line(msg);
}

void tcp_server_broadcast_ai_error(const char *error_text)
{
    char msg[640];
    snprintf(msg, sizeof(msg), "AI_ERROR:%s\n",
             error_text && error_text[0] ? error_text : "DeepSeek request failed");
    broadcast_line(msg);
}

void tcp_server_broadcast_ai_status(uint8_t status, uint8_t risk)
{
    char msg[128];
    uint32_t now = time_sync_is_ready() ? time_sync_unix() : 0;
    snprintf(msg, sizeof(msg), "AI:STATUS=%u;RISK=%u;PENDING=%s;LAST=%lu\n",
             status, risk, status == 2 ? "true" : "false", (unsigned long)now);
    broadcast_line(msg);
}

void tcp_server_broadcast_device_status(uint8_t device_id, uint8_t state)
{
    char msg[48];
    snprintf(msg, sizeof(msg), "DEVICE:%u:%s\n", device_id, state ? "ON" : "OFF");
    broadcast_line(msg);
}

void tcp_server_broadcast_threshold_ack(uint8_t sensor_id, uint8_t status)
{
    char msg[64];
    snprintf(msg, sizeof(msg), "THRESH:%s:%s\n", sensor_id_to_key(sensor_id), status ? "OK" : "ERROR");
    broadcast_line(msg);
}
