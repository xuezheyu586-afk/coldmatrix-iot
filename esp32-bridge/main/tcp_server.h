#ifndef TCP_SERVER_H
#define TCP_SERVER_H

#include "protocol.h"

void tcp_server_init(void);
void tcp_server_broadcast_env(const SensorData_t *data);
void tcp_server_broadcast_ai_text(const char *ai_text);
void tcp_server_broadcast_ai_error(const char *error_text);
void tcp_server_broadcast_ai_status(uint8_t status, uint8_t risk);
void tcp_server_broadcast_device_status(uint8_t device_id, uint8_t state);
void tcp_server_broadcast_threshold_ack(uint8_t sensor_id, uint8_t status);

#endif
