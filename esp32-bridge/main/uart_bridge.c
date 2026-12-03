#include "uart_bridge.h"
#include "driver/uart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_log.h"

static const char *TAG = "uart_bridge";
static QueueHandle_t uart_queue = NULL;

static uint8_t ring_buf[RING_BUF_SIZE];
static volatile uint16_t ring_head = 0;
static volatile uint16_t ring_tail = 0;

static void uart_event_task(void *arg)
{
    uart_event_t event;
    uint8_t tmp_buf[256];

    while (1) {
        if (xQueueReceive(uart_queue, &event, portMAX_DELAY)) {
            switch (event.type) {
                case UART_DATA: {
                    int len = uart_read_bytes(UART_NUM, tmp_buf, event.size, pdMS_TO_TICKS(10));
                    for (int i = 0; i < len; i++) {
                        uint16_t next_head = (ring_head + 1) % RING_BUF_SIZE;
                        if (next_head != ring_tail) {
                            ring_buf[ring_head] = tmp_buf[i];
                            ring_head = next_head;
                        }
                    }
                    break;
                }
                case UART_FIFO_OVF:
                    ESP_LOGW(TAG, "UART FIFO overflow");
                    uart_flush_input(UART_NUM);
                    xQueueReset(uart_queue);
                    break;
                case UART_BUFFER_FULL:
                    ESP_LOGW(TAG, "UART buffer full");
                    uart_flush_input(UART_NUM);
                    xQueueReset(uart_queue);
                    break;
                default:
                    break;
            }
        }
    }
}

void uart_bridge_init(void)
{
    uart_config_t uart_config = {
        .baud_rate = UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_APB,
    };

    ESP_ERROR_CHECK(uart_driver_install(UART_NUM, UART_BUF_SIZE, UART_BUF_SIZE, 20, &uart_queue, 0));
    ESP_ERROR_CHECK(uart_param_config(UART_NUM, &uart_config));
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM, UART_TX_PIN, UART_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    xTaskCreate(uart_event_task, "uart_event", 4096, NULL, 5, NULL);

    ESP_LOGI(TAG, "UART bridge initialized: UART%d, TX=%d, RX=%d, baud=%d",
             UART_NUM, UART_TX_PIN, UART_RX_PIN, UART_BAUD_RATE);
}

void uart_bridge_send(const uint8_t *data, uint16_t len)
{
    uart_write_bytes(UART_NUM, data, len);
}

bool uart_bridge_read_byte(uint8_t *byte)
{
    if (ring_head == ring_tail) {
        return false;
    }
    *byte = ring_buf[ring_tail];
    ring_tail = (ring_tail + 1) % RING_BUF_SIZE;
    return true;
}
