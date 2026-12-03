#ifndef WIFI_STA_H
#define WIFI_STA_H

#include <stdbool.h>
#include <stddef.h>

#include "wifi_config.h"
#define WIFI_MAX_RETRY      15

void wifi_sta_init(void);
bool wifi_sta_is_connected(void);
void wifi_sta_get_ip(char *ip_str, size_t len);

#endif
