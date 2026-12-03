#ifndef __INTERRUPT_H
#define __INTERRUPT_H

#include "stm32f1xx_hal.h"
#include <math.h>

#define FILTER_SIZE  5

extern uint16_t adc_buf[2];
extern uint16_t g_lux;
extern float g_wind_level;

#endif
