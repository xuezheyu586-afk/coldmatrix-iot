#include "time_sync.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <time.h>
#include <sys/time.h>
#include <string.h>
#include <stdlib.h>

static const char *TAG = "time_sync";
static volatile bool s_time_ready = false;

static bool system_time_is_valid(void)
{
    time_t now;
    time(&now);
    return now > 1577836800; /* 2020-01-01 */
}

static void time_sync_notification_cb(struct timeval *tv)
{
    ESP_LOGI(TAG, "Time synchronized via NTP");
    s_time_ready = true;
}

void time_sync_init(void)
{
    ESP_LOGI(TAG, "Initializing SNTP");
    setenv("TZ", "CST-8", 1);
    tzset();

    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "pool.ntp.org");
    esp_sntp_set_time_sync_notification_cb(time_sync_notification_cb);
    esp_sntp_init();
}

bool time_sync_wait(uint32_t timeout_ms)
{
    TickType_t start = xTaskGetTickCount();
    TickType_t timeout_ticks = pdMS_TO_TICKS(timeout_ms);

    while ((xTaskGetTickCount() - start) <= timeout_ticks) {
        if (system_time_is_valid()) {
            char buf[32];
            s_time_ready = true;
            time_sync_format(buf, sizeof(buf));
            ESP_LOGI(TAG, "Time ready: %s", buf);
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }

    ESP_LOGW(TAG, "NTP time not ready after %lu ms", (unsigned long)timeout_ms);
    return false;
}

bool time_sync_is_ready(void)
{
    if (!s_time_ready && system_time_is_valid()) {
        s_time_ready = true;
    }
    return s_time_ready;
}

uint32_t time_sync_unix(void)
{
    time_t now;
    time(&now);
    return (uint32_t)now;
}

void time_sync_format(char *buf, size_t size)
{
    time_t now;
    struct tm timeinfo;
    time(&now);
    localtime_r(&now, &timeinfo);
    strftime(buf, size, "%Y-%m-%d %H:%M:%S", &timeinfo);
}
