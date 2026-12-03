#ifndef __DHT11_H
#define __DHT11_H

#include "stm32f1xx_hal.h"

#define DHT11_PORT      GPIOB
#define DHT11_PIN       GPIO_PIN_1

void DHT11_Init(void);
uint8_t DHT11_Read(float *temperature, float *humidity);

#endif
