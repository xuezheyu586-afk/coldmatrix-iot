#ifndef __BME280_H
#define __BME280_H

#include "stm32f1xx_hal.h"

#define BME280_ADDR              (0x76 << 1)

#define BME280_REG_CHIPID        0xD0
#define BME280_REG_SOFTRESET     0xE0
#define BME280_REG_STATUS        0xF3
#define BME280_REG_CTRL_MEAS     0xF4
#define BME280_REG_CONFIG        0xF5
#define BME280_REG_PRESS_MSB     0xF7

#define BME280_CHIPID_VALUE      0x58
#define BME280_SOFTRESET_KEY     0xB6

typedef struct {
    uint16_t dig_T1;
    int16_t  dig_T2;
    int16_t  dig_T3;
    uint16_t dig_P1;
    int16_t  dig_P2;
    int16_t  dig_P3;
    int16_t  dig_P4;
    int16_t  dig_P5;
    int16_t  dig_P6;
    int16_t  dig_P7;
    int16_t  dig_P8;
    int16_t  dig_P9;
    int32_t  t_fine;
} BME280_CalibData_t;

typedef struct {
    float temperature;
    float pressure;
    float humidity;
} BME280_Data_t;

extern I2C_HandleTypeDef hi2c1;

uint8_t BME280_Init(void);
uint8_t BME280_Read(BME280_Data_t *data);

#endif
