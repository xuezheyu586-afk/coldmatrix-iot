/**
  ******************************************************************************
  * @file    cjmcu8118.h
  * @brief   CCS811 空气质量传感器驱动（仅气体检测）
  *
  *          硬件接线：
  *          模块SCL → STM32 PB6 (I2C1_SCL)
  *          模块SDA → STM32 PB7 (I2C1_SDA)
  *          模块WAKE → GND（始终唤醒）
  *          模块VCC → 3.3V
  *          模块GND → GND
  ******************************************************************************
  */

#ifndef __CJMCU8118_H
#define __CJMCU8118_H

#include "stm32f1xx_hal.h"

/* ======================== CCS811 寄存器定义 ======================== */

#define CCS811_ADDR             (0x5A << 1)

#define CCS811_REG_STATUS       0x00
#define CCS811_REG_MEAS_MODE    0x01
#define CCS811_REG_ALG_RESULT   0x02
#define CCS811_REG_ENV_DATA     0x05
#define CCS811_REG_HW_ID        0x20
#define CCS811_REG_APP_START    0xF4
#define CCS811_REG_SW_RESET     0xFF

#define CCS811_STATUS_DATA_RDY  (1 << 3)
#define CCS811_STATUS_APP_VALID (1 << 4)

#define CCS811_MODE_1SEC        1

/* ======================== 错误码 ======================== */

#define CJMCU_OK                0
#define CJMCU_ERR_I2C           1
#define CJMCU_ERR_HWID          2
#define CJMCU_ERR_APP           3
#define CJMCU_ERR_RESET         4
#define CJMCU_ERR_DATA_RDY      5

/* ======================== 数据结构 ======================== */

typedef struct {
    float temperature;      /* 温度 ℃（来自DHT11） */
    float humidity;         /* 湿度 %RH（来自DHT11） */
    uint16_t eCO2;          /* 等效CO2 ppm */
    uint16_t TVOC;          /* 总挥发性有机物 ppb */
} CJMCU8118_Data_t;

/* ======================== 全局I2C句柄 ======================== */

extern I2C_HandleTypeDef hi2c1;

/* ======================== 函数声明 ======================== */

void CJMCU8118_Hardware_Init(void);
uint8_t CJMCU8118_Init(void);
uint8_t CJMCU8118_ReadGas(uint16_t *eco2, uint16_t *tvoc);
HAL_StatusTypeDef CJMCU8118_SetEnvironment(float humidity, float temperature);

#endif /* __CJMCU8118_H */
