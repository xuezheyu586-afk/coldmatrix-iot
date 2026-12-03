idf_component_register(SRCS "gb2312_conv.c" "main.c" "wifi_sta.c" "uart_bridge.c" "protocol.c" "http_server.c" "tcp_server.c" "time_sync.c" "asrpro.c" "deepseek.c"
                       INCLUDE_DIRS "."
                       REQUIRES driver esp_wifi esp_netif esp_event lwip json nvs_flash
                                esp_http_client esp_http_server mbedtls)
