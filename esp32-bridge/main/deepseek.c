#include "deepseek.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "deepseek";
static const char *NVS_NAMESPACE = "deepseek";
static const char *NVS_KEY_API = "api_key";

#define DEEPSEEK_KEY_BUF 160
#define DEEPSEEK_HTTP_BUF 12288

//static char s_api_key[DEEPSEEK_KEY_BUF];
static char s_api_key[DEEPSEEK_KEY_BUF];
static SemaphoreHandle_t s_chat_mutex;

typedef struct {
    char *buffer;
    size_t buf_size;
    size_t received;
    bool truncated;
} http_response_t;

static void json_escape(const char *src, char *dst, size_t dst_len)
{
    size_t j = 0;
    for (size_t i = 0; src[i] && j + 1 < dst_len; i++) {
        const char *escaped = NULL;
        switch (src[i]) {
            case '"': escaped = "\\\""; break;
            case '\\': escaped = "\\\\"; break;
            case '\n': escaped = "\\n"; break;
            case '\r': escaped = "\\r"; break;
            case '\t': escaped = "\\t"; break;
            default: break;
        }
        if (escaped) {
            if (j + 2 >= dst_len) break;
            dst[j++] = escaped[0];
            dst[j++] = escaped[1];
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

static void build_system_prompt(const SensorData_t *sensor, char *prompt, size_t len)
{
    if (sensor == NULL) {
        snprintf(prompt, len,
            "你是智能环境监测助手。请用简洁中文回答，每次控制在200字以内。"
            "设备控制建议必须单独使用 DEVICE1=ON/OFF 到 DEVICE6=ON/OFF 格式。");
        return;
    }

    snprintf(prompt, len,
        "你是智能移动冷库环境监测助手。当前数据：温度 %.1f°C，湿度 %.1f%%，"
        "CO2 %u ppm，TVOC %u ppb，气压 %u hPa，光照 %u Lux，"
        "风速 %.3f m/s，纬度 %.4f，经度 %.4f。"
        "请用简洁中文回答，每次控制在200字以内。"
        "如需控制设备，必须单独使用 DEVICE1=ON/OFF 到 DEVICE6=ON/OFF 格式。",
        sensor->temperature / 100.0,
        sensor->humidity / 100.0,
        sensor->eco2,
        sensor->tvoc,
        sensor->pressure,
        sensor->lux,
        sensor->wind / 1000.0,
        sensor->latitude / 10000.0,
        sensor->longitude / 10000.0);
}

static bool parse_response(const char *json, char *content, size_t content_len)
{
    bool ok = false;
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        ESP_LOGE(TAG, "DeepSeek response is not valid JSON");
        return false;
    }

    cJSON *choices = cJSON_GetObjectItemCaseSensitive(root, "choices");
    cJSON *first = cJSON_IsArray(choices) ? cJSON_GetArrayItem(choices, 0) : NULL;
    cJSON *message = first ? cJSON_GetObjectItemCaseSensitive(first, "message") : NULL;
    cJSON *text = message ? cJSON_GetObjectItemCaseSensitive(message, "content") : NULL;
    if (cJSON_IsString(text) && text->valuestring && text->valuestring[0]) {
        snprintf(content, content_len, "%s", text->valuestring);
        ok = true;
    }
    cJSON_Delete(root);
    return ok;
}

static void parse_error_message(const char *json, char *message, size_t message_len)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) return;
    cJSON *error = cJSON_GetObjectItemCaseSensitive(root, "error");
    cJSON *text = error ? cJSON_GetObjectItemCaseSensitive(error, "message") : NULL;
    if (cJSON_IsString(text) && text->valuestring) {
        snprintf(message, message_len, "%s", text->valuestring);
    }
    cJSON_Delete(root);
}

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    http_response_t *resp = (http_response_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && resp && evt->data_len > 0) {
        size_t remaining = resp->buf_size - resp->received - 1;
        size_t copy_len = (size_t)evt->data_len < remaining ? (size_t)evt->data_len : remaining;
        if (copy_len > 0) {
            memcpy(resp->buffer + resp->received, evt->data, copy_len);
            resp->received += copy_len;
            resp->buffer[resp->received] = '\0';
        }
        if (copy_len < (size_t)evt->data_len) resp->truncated = true;
    }
    return ESP_OK;
}

void deepseek_init(void)
{
    if (!s_chat_mutex) s_chat_mutex = xSemaphoreCreateMutex();
    s_api_key[0] = '\0';

    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) == ESP_OK) {
        size_t len = sizeof(s_api_key);
        if (nvs_get_str(nvs, NVS_KEY_API, s_api_key, &len) != ESP_OK) {
            s_api_key[0] = '\0';
        }
        nvs_close(nvs);
    }
    ESP_LOGI(TAG, "DeepSeek initialized, key configured=%s, model=%s",
             s_api_key[0] ? "yes" : "no", DEEPSEEK_MODEL);
}

bool deepseek_set_api_key(const char *api_key)
{
    if (!api_key || strncmp(api_key, "sk-", 3) != 0) return false;
    size_t len = strlen(api_key);
    if (len < 16 || len >= sizeof(s_api_key)) return false;

    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs) != ESP_OK) return false;
    esp_err_t err = nvs_set_str(nvs, NVS_KEY_API, api_key);
    if (err == ESP_OK) err = nvs_commit(nvs);
    nvs_close(nvs);
    if (err != ESP_OK) return false;

    if (s_chat_mutex) xSemaphoreTake(s_chat_mutex, portMAX_DELAY);
    snprintf(s_api_key, sizeof(s_api_key), "%s", api_key);
    if (s_chat_mutex) xSemaphoreGive(s_chat_mutex);
    ESP_LOGI(TAG, "DeepSeek API key updated in NVS");
    return true;
}

bool deepseek_api_key_is_configured(void)
{
    return s_api_key[0] != '\0';
}

bool deepseek_chat(const char *user_message, const SensorData_t *sensor_data,
                   char *response, size_t response_len)
{
    bool success = false;
    char *resp_buf = NULL;
    esp_http_client_handle_t client = NULL;

    if (!user_message || !response || response_len == 0) return false;
    response[0] = '\0';
    if (!deepseek_api_key_is_configured()) {
        snprintf(response, response_len, "DeepSeek API密钥未配置，请在PC控制端设置新密钥");
        return false;
    }
    if (!s_chat_mutex) s_chat_mutex = xSemaphoreCreateMutex();
    if (!s_chat_mutex || xSemaphoreTake(s_chat_mutex, pdMS_TO_TICKS(5000)) != pdTRUE) {
        snprintf(response, response_len, "DeepSeek请求繁忙，请稍后重试");
        return false;
    }

    static char system_prompt[1200];
    static char escaped_user[1400];
    static char escaped_system[1600];
    static char post_data[4600];
    build_system_prompt(sensor_data, system_prompt, sizeof(system_prompt));
    json_escape(user_message, escaped_user, sizeof(escaped_user));
    json_escape(system_prompt, escaped_system, sizeof(escaped_system));

    int post_len = snprintf(post_data, sizeof(post_data),
        "{\"model\":\"%s\",\"messages\":["
        "{\"role\":\"system\",\"content\":\"%s\"},"
        "{\"role\":\"user\",\"content\":\"%s\"}],"
        "\"stream\":false,\"max_tokens\":512}",
        DEEPSEEK_MODEL, escaped_system, escaped_user);
    if (post_len < 0 || post_len >= (int)sizeof(post_data)) {
        snprintf(response, response_len, "DeepSeek请求内容过长");
        goto cleanup;
    }

    resp_buf = calloc(1, DEEPSEEK_HTTP_BUF);
    if (!resp_buf) {
        snprintf(response, response_len, "ESP32内存不足，无法请求DeepSeek");
        goto cleanup;
    }
    http_response_t http_resp = {
        .buffer = resp_buf,
        .buf_size = DEEPSEEK_HTTP_BUF,
        .received = 0,
        .truncated = false,
    };
    esp_http_client_config_t config = {
        .url = DEEPSEEK_API_URL,
        .method = HTTP_METHOD_POST,
        .timeout_ms = DEEPSEEK_TIMEOUT_MS,
        .event_handler = http_event_handler,
        .user_data = &http_resp,
        .disable_auto_redirect = false,
        .transport_type = HTTP_TRANSPORT_OVER_SSL,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    client = esp_http_client_init(&config);
    if (!client) {
        snprintf(response, response_len, "DeepSeek HTTP客户端初始化失败");
        goto cleanup;
    }

    char auth_header[DEEPSEEK_KEY_BUF + 16];
    snprintf(auth_header, sizeof(auth_header), "Bearer %s", s_api_key);
    esp_http_client_set_header(client, "Authorization", auth_header);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, post_data, post_len);

    ESP_LOGI(TAG, "Sending DeepSeek request, model=%s, bytes=%d", DEEPSEEK_MODEL, post_len);
    esp_err_t err = esp_http_client_perform(client);
    int status_code = esp_http_client_get_status_code(client);
    ESP_LOGI(TAG, "DeepSeek HTTP status=%d err=%s bytes=%u truncated=%d",
             status_code, esp_err_to_name(err), (unsigned)http_resp.received, http_resp.truncated);

    if (err == ESP_OK && status_code == 200 && !http_resp.truncated &&
        parse_response(resp_buf, response, response_len)) {
        success = true;
    } else if (status_code == 401 || status_code == 403) {
        snprintf(response, response_len, "DeepSeek密钥验证失败，请更换新密钥");
    } else if (status_code == 429) {
        snprintf(response, response_len, "DeepSeek请求频率或余额受限，请稍后重试");
    } else if (http_resp.truncated) {
        snprintf(response, response_len, "DeepSeek响应过长，ESP32缓冲区不足");
    } else {
        snprintf(response, response_len, "DeepSeek请求失败(HTTP %d, %s)",
                 status_code, esp_err_to_name(err));
        if (http_resp.received > 0) parse_error_message(resp_buf, response, response_len);
    }

cleanup:
    if (client) esp_http_client_cleanup(client);
    free(resp_buf);
    xSemaphoreGive(s_chat_mutex);
    return success;
}
