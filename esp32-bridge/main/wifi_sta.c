#include "wifi_sta.h"
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/timers.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "lwip/ip_addr.h"

static const char *TAG = "wifi_sta";

#define WIFI_CONNECTED_BIT  BIT0
#define WIFI_FAIL_BIT       BIT1

/* 每 30 分钟重置重试计数器，防止长时间运行后因累计断连而放弃 */
#define WIFI_RETRY_RESET_INTERVAL_MS  (30 * 60 * 1000)
/* 每 5 分钟检查一次连接状态 */
#define WIFI_KEEPALIVE_INTERVAL_MS    (5 * 60 * 1000)

static EventGroupHandle_t s_wifi_event_group;
static int s_retry_num = 0;
static char s_ip_str[16] = {0};
static bool s_connected = false;
static TimerHandle_t s_retry_reset_timer = NULL;
static TimerHandle_t s_keepalive_timer = NULL;

/* 断开原因 → 可读字符串 */
static const char *wifi_disconnect_reason_str(uint8_t reason)
{
    switch (reason) {
        case 1:  return "UNSPECIFIED";
        case 2:  return "AUTH_EXPIRE";
        case 3:  return "AUTH_LEAVE";
        case 4:  return "ASSOC_EXPIRE";
        case 5:  return "ASSOC_TOOMANY";
        case 6:  return "NOT_AUTHED";
        case 7:  return "NOT_ASSOCED";
        case 8:  return "ASSOC_LEAVE";
        case 9:  return "ASSOC_NOT_AUTHED";
        case 200: return "BEACON_TIMEOUT";
        case 201: return "NO_AP_FOUND";
        case 202: return "AUTH_FAIL";
        case 203: return "ASSOC_FAIL";
        case 204: return "HANDSHAKE_TIMEOUT";
        case 205: return "CONNECTION_FAIL";
        default:  return "UNKNOWN";
    }
}

static void retry_reset_callback(TimerHandle_t timer)
{
    if (s_retry_num > 0) {
        ESP_LOGI(TAG, "Periodic retry counter reset (was %d)", s_retry_num);
        s_retry_num = 0;
    }
}

static void keepalive_callback(TimerHandle_t timer)
{
    if (!s_connected) {
        ESP_LOGW(TAG, "Keepalive check: WiFi not connected, triggering reconnect...");
        s_retry_num = 0;  /* 重置计数器，给予重新连接的机会 */
        esp_wifi_connect();
    }
}

static void event_handler(void *arg, esp_event_base_t event_base,
                          int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "STA started, connecting to AP...");
        esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_CONNECTED) {
        wifi_event_sta_connected_t *event = (wifi_event_sta_connected_t *)event_data;
        ESP_LOGI(TAG, "Connected to AP (channel=%d, bssid=%02x:%02x:%02x:%02x:%02x:%02x)",
                 event->channel,
                 event->bssid[0], event->bssid[1], event->bssid[2],
                 event->bssid[3], event->bssid[4], event->bssid[5]);
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *event = (wifi_event_sta_disconnected_t *)event_data;
        s_connected = false;
        ESP_LOGW(TAG, "Disconnected from AP, reason=%d (%s), rssi=%d",
                 event->reason, wifi_disconnect_reason_str(event->reason), event->rssi);

        /* beacon_timeout / no_ap_found 通常是省电模式兼容性问题 */
        if (event->reason == 200 || event->reason == 201) {
            ESP_LOGW(TAG, "Beacon loss / AP not found — may be power-save compatibility issue");
        }

        if (s_retry_num < WIFI_MAX_RETRY) {
            esp_wifi_connect();
            s_retry_num++;
            ESP_LOGI(TAG, "Retry connecting to AP (%d/%d)", s_retry_num, WIFI_MAX_RETRY);
        } else {
            ESP_LOGE(TAG, "Max retry (%d) reached, giving up. Will retry on keepalive timer.", WIFI_MAX_RETRY);
            xEventGroupSetBits(s_wifi_event_group, WIFI_FAIL_BIT);
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        snprintf(s_ip_str, sizeof(s_ip_str), IPSTR, IP2STR(&event->ip_info.ip));
        ESP_LOGI(TAG, "Got IP: %s", s_ip_str);
        s_retry_num = 0;
        s_connected = true;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

void wifi_sta_init(void)
{
    s_wifi_event_group = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_t *sta_netif = esp_netif_create_default_wifi_sta();

    /* DHCP mode - let the hotspot assign IP */
    /* DNS: AliDNS primary + Google fallback */
    esp_netif_dns_info_t dns_main = { .ip.u_addr.ip4.addr = esp_ip4addr_aton("223.5.5.5"), .ip.type = ESP_IPADDR_TYPE_V4 };
    esp_netif_dns_info_t dns_fallback = { .ip.u_addr.ip4.addr = esp_ip4addr_aton("8.8.8.8"), .ip.type = ESP_IPADDR_TYPE_V4 };
    esp_netif_set_dns_info(sta_netif, ESP_NETIF_DNS_MAIN, &dns_main);
    esp_netif_set_dns_info(sta_netif, ESP_NETIF_DNS_FALLBACK, &dns_fallback);

    ESP_LOGI(TAG, "Using DHCP mode, DNS: 223.5.5.5 / 8.8.8.8");

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_instance_t instance_any_id;
    esp_event_handler_instance_t instance_got_ip;
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                    &event_handler, NULL, &instance_any_id));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                    &event_handler, NULL, &instance_got_ip));

    wifi_config_t wifi_config = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASSWORD,
            .threshold.authmode = WIFI_AUTH_WPA2_PSK,
            .pmf_cfg = {
                .capable = true,
                .required = false,
            },
        },
    };
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    /* 关键：禁用 WiFi 省电模式，解决手机热点兼容性导致的频繁断连 */
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_LOGI(TAG, "WiFi power save DISABLED for hotspot stability");

    /* 启动定时器：周期性重置重试计数器，防止长时间运行后放弃连接 */
    s_retry_reset_timer = xTimerCreate("wifi_rst_retry",
                        pdMS_TO_TICKS(WIFI_RETRY_RESET_INTERVAL_MS),
                        pdTRUE, NULL, retry_reset_callback);
    xTimerStart(s_retry_reset_timer, 0);

    /* 启动保活定时器：定期检查连接状态，断开时主动重连 */
    s_keepalive_timer = xTimerCreate("wifi_keepalive",
                        pdMS_TO_TICKS(WIFI_KEEPALIVE_INTERVAL_MS),
                        pdTRUE, NULL, keepalive_callback);
    xTimerStart(s_keepalive_timer, 0);

    ESP_LOGI(TAG, "WiFi STA initialized, connecting to: %s", WIFI_SSID);

    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group,
                      WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                      pdFALSE, pdFALSE, portMAX_DELAY);

    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "Connected to AP");
    } else if (bits & WIFI_FAIL_BIT) {
        ESP_LOGE(TAG, "Failed to connect to AP");
    }
}

bool wifi_sta_is_connected(void)
{
    return s_connected;
}

void wifi_sta_get_ip(char *ip_str, size_t len)
{
    strncpy(ip_str, s_ip_str, len);
}
