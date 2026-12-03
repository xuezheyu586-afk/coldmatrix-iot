#ifndef UART_BRIDGE_H
#define UART_BRIDGE_H

#include <stdint.h>
#include <stdbool.h>

#define UART_NUM           UART_NUM_0
#define UART_TX_PIN        43
#define UART_RX_PIN        44
#define UART_BAUD_RATE     115200
#define UART_BUF_SIZE      1024
#define RING_BUF_SIZE      512

void uart_bridge_init(void);
void uart_bridge_send(const uint8_t *data, uint16_t len);
bool uart_bridge_read_byte(uint8_t *byte);

#endif
