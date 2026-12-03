#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "wifi_sta.h"
#include "uart_bridge.h"
#include "protocol.h"
#include "http_server.h"
#include "tcp_server.h"
#include "time_sync.h"
#include "asrpro.h"
#include "deepseek.h"
#include "gb2312_conv.h"
#include "driver/uart.h"
#include <string.h>

static const char *TAG = "main";

/* ---- AI异步任务 ---- */
static TaskHandle_t g_ai_task_handle = NULL;
static SensorData_t g_ai_sensor_snapshot;
static volatile bool g_ai_request_pending = false;

static void ai_analysis_task(void *arg)
{
    uint8_t frame[256];
    uint16_t frame_len;
    char *ai_response = NULL;
    uint8_t *gb_buf = NULL;

    /* 在任务栈外分配大缓冲区，避免栈溢出 */
    ai_response = malloc(DEEPSEEK_RESP_BUF);
    gb_buf = malloc(512);
    if (!ai_response || !gb_buf) {
        ESP_LOGE(TAG, "AI task: failed to allocate buffers");
        goto cleanup;
    }

    while (1) {
        /* 等待主循环触发AI分析 */
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);

        ESP_LOGI(TAG, "AI task: analysis started");

        /* 1. 通知STM32：AI开始分析 */
        protocol_build_ai_status_frame(frame, &frame_len, 1, 0);
        uart_bridge_send(frame, frame_len);
        tcp_server_broadcast_ai_status(1, 0);

        /* 2. 调用DeepSeek（此操作阻塞最多30秒，但不影响主循环） */
        ESP_LOGI(TAG, "AI task: calling DeepSeek API...");
        if (deepseek_chat("请用100字以内分析当前环境数据，"
                          "指出异常指标并给出简短建议。",
                          &g_ai_sensor_snapshot, ai_response, DEEPSEEK_RESP_BUF)) {
            ESP_LOGI(TAG, "AI response (UTF-8): %s", ai_response);

            /* 3. UTF-8 → GB2312 转换 */
            int gb_len = utf8_to_gb2312(ai_response, gb_buf, 512);
            if (gb_len <= 0) {
                ESP_LOGW(TAG, "GB2312 conversion returned %d, using raw text", gb_len);
                protocol_build_display_frame(frame, &frame_len, ai_response);
            } else {
                ESP_LOGI(TAG, "GB2312 converted: %d bytes", gb_len);
                protocol_build_display_frame(frame, &frame_len, (const char *)gb_buf);
            }
            uart_bridge_send(frame, frame_len);
            ESP_LOGI(TAG, "AI analysis sent to STM32 display");

            /* 4. 通知ASRPRO */
            const uint8_t done_signal[] = {0xAA, 0xBB, 0xCC};
            uart_write_bytes(ASRPRO_UART_NUM, done_signal, sizeof(done_signal));

            /* 5. 风险评估 */
            uint8_t risk = 0;
            if (strstr(ai_response, "危险") || strstr(ai_response, "严重")
                || strstr(ai_response, "超标")) {
                risk = 2;
            } else if (strstr(ai_response, "注意") || strstr(ai_response, "警告")
                       || strstr(ai_response, "偏高") || strstr(ai_response, "偏低")
                       || strstr(ai_response, "异常")) {
                risk = 1;
            }
            protocol_build_ai_status_frame(frame, &frame_len, 0, risk);
            uart_bridge_send(frame, frame_len);

            /* 6. 通过TCP向PC端广播AI分析结果 */
            tcp_server_broadcast_ai_text(ai_response);
            tcp_server_broadcast_ai_status(0, risk);
            ESP_LOGI(TAG, "AI task: analysis completed, risk=%d", risk);

        } else {
            ESP_LOGE(TAG, "AI task: DeepSeek API call failed");

            protocol_build_ai_status_frame(frame, &frame_len, 3, 0);
            uart_bridge_send(frame, frame_len);
            tcp_server_broadcast_ai_status(3, 0);
            tcp_server_broadcast_ai_error(ai_response);

            /* 向STM32屏幕发送错误提示 */
            static const uint8_t err_gb[] = {
                0x41, 0x49, 0xB7, 0xFE, 0xCE, 0xF1, 0xC7, 0xEB,
                0xC7, 0xF3, 0xCA, 0xA7, 0xB0, 0xDC, 0xA3, 0xAC,
                0xC7, 0xEB, 0xBC, 0xEC, 0xB2, 0xE9,
                0x57, 0x69, 0x46, 0x69, 0xC1, 0xAC, 0xBD, 0xD3,
                0x00
            };
            protocol_build_display_frame(frame, &frame_len, (const char *)err_gb);
            uart_bridge_send(frame, frame_len);
            ESP_LOGI(TAG, "AI task: error text sent to STM32");
        }
    }

cleanup:
    free(ai_response);
    free(gb_buf);
    g_ai_task_handle = NULL;
    vTaskDelete(NULL);
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== ESP32-S3 Bridge Starting ===");

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    protocol_init();

    ESP_LOGI(TAG, "Initializing WiFi STA...");
    wifi_sta_init();

    char ip[16];
    wifi_sta_get_ip(ip, sizeof(ip));
    ESP_LOGI(TAG, "WiFi connected, IP: %s", ip);

    ESP_LOGI(TAG, "Initializing UART bridge...");
    uart_bridge_init();

    ESP_LOGI(TAG, "Starting network time synchronization...");
    time_sync_init();
    time_sync_wait(15000);

    ESP_LOGI(TAG, "Initializing DeepSeek AI module...");
    deepseek_init();

    ESP_LOGI(TAG, "Initializing HTTP server...");
    http_server_init();

    ESP_LOGI(TAG, "Initializing TCP server...");
    tcp_server_init();

    ESP_LOGI(TAG, "Initializing ASRPRO voice module...");
    asrpro_init();

    /* 创建独立的AI分析任务（避免阻塞主循环） */
    xTaskCreate(ai_analysis_task, "ai_task", 8192, NULL, 3, &g_ai_task_handle);
    ESP_LOGI(TAG, "AI analysis task created");

    ESP_LOGI(TAG, "=== System Ready ===");
    ESP_LOGI(TAG, "Open browser: http://%s", ip);

    while (1) {
        static TickType_t last_time_sync_tick = 0;
        static TickType_t last_heartbeat_tick = 0;
        TickType_t now_tick = xTaskGetTickCount();

        /* ---- 心跳帧：每2秒发送，维持STM32 networkReady标志 ----
         * 使用 CMD_AI_ANALYSIS + total=0 (STM32收到后仅更新lastEspDataTime，
         * 不做任何AI分析处理，不影响AI状态显示) */
        if ((now_tick - last_heartbeat_tick) >= pdMS_TO_TICKS(2000)) {
            uint8_t hb_frame[16];
            uint16_t hb_len;
            const uint8_t hb_dummy = 0;
            protocol_build_ai_analysis_frame(hb_frame, &hb_len,
                                              0, 0, &hb_dummy, 0);
            uart_bridge_send(hb_frame, hb_len);
            last_heartbeat_tick = now_tick;
        }

        /* ---- 时间同步帧：NTP就绪后每10秒发送 ---- */
        if (time_sync_is_ready() &&
            (last_time_sync_tick == 0 ||
             (now_tick - last_time_sync_tick) >= pdMS_TO_TICKS(10000))) {
            uint8_t frame[16];
            uint16_t frame_len;
            uint32_t unix_time = time_sync_unix();
            protocol_build_time_sync_frame(frame, &frame_len, unix_time);
            uart_bridge_send(frame, frame_len);
            last_time_sync_tick = now_tick;
            ESP_LOGI(TAG, "Time sync sent to STM32: %lu", (unsigned long)unix_time);
        }

        uint8_t byte;
        if (uart_bridge_read_byte(&byte)) {
            if (protocol_parse_byte(byte, &g_sensor_data)) {
                if (time_sync_is_ready()) {
                    g_sensor_data.timestamp = time_sync_unix();
                }
                g_sensor_data_ready = true;
                ESP_LOGI(TAG, "Sensor: T=%.1fC H=%.1f%% CO2=%d VOC=%d",
                         g_sensor_data.temperature / 100.0,
                         g_sensor_data.humidity / 100.0,
                         g_sensor_data.eco2,
                         g_sensor_data.tvoc);
                tcp_server_broadcast_env(&g_sensor_data);
            }
            if (g_device_status_ready) {
                DeviceStatus_t status = g_device_status;
                g_device_status_ready = false;
                tcp_server_broadcast_device_status(status.device_id, status.state);
            }
            if (g_threshold_ack_ready) {
                ThresholdAck_t ack = g_threshold_ack;
                g_threshold_ack_ready = false;
                tcp_server_broadcast_threshold_ack(ack.sensor_id, ack.status);
            }
        }

        VoiceQuery_t query;
        if (asrpro_read_query(&query)) {
            ESP_LOGI(TAG, "Voice query received: type=0x%02X", query.query_type);

            if (IS_CTRL_CMD(query.query_type)) {
                // 系统控制命令 → 转发到STM32
                uint8_t frame[16];
                uint16_t frame_len;
                protocol_build_system_ctrl_frame(frame, &frame_len, query.query_type);
                uart_bridge_send(frame, frame_len);
                ESP_LOGI(TAG, "System ctrl forwarded to STM32: 0x%02X", query.query_type);
            } else if (query.query_type == QUERY_AI_ANALYSIS) {
                // AI智能分析 → 异步触发（不阻塞主循环）
                ESP_LOGI(TAG, "Voice query: AI analysis requested");

                // 1. 立即通知STM32：AI开始分析
                uint8_t frame[16];
                uint16_t frame_len;
                protocol_build_ai_status_frame(frame, &frame_len, 1, 0);
                uart_bridge_send(frame, frame_len);
                tcp_server_broadcast_ai_status(1, 0);
                ESP_LOGI(TAG, "AI status sent: ANALYZING");

                // 2. 快照当前传感器数据（线程安全）
                g_ai_sensor_snapshot = g_sensor_data;

                // 3. 唤醒AI任务进行实际分析（主循环立即返回）
                if (g_ai_task_handle) {
                    xTaskNotifyGive(g_ai_task_handle);
                    ESP_LOGI(TAG, "AI task notified");
                } else {
                    ESP_LOGE(TAG, "AI task not available!");
                    protocol_build_ai_status_frame(frame, &frame_len, 3, 0);
                    uart_bridge_send(frame, frame_len);
                    tcp_server_broadcast_ai_status(3, 0);
                }
            } else {
                // 传感器查询命令 → TTS语音播报
                asrpro_send_sensor_data(query.query_type, &g_sensor_data);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
