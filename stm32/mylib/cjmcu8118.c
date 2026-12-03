/**
  ******************************************************************************
  * @file    cjmcu8118.c
  * @brief   CCS811 空气质量传感器驱动实现（仅气体检测）
  *
  *          I2C1由CubeMX的MX_I2C1_Init()初始化（PB6=SCL, PB7=SDA, 100kHz）
  *          WAKE引脚直接接GND（始终唤醒）
  ******************************************************************************
  */

#include "cjmcu8118.h"

static void I2C_BusRecovery(void);

/* ======================================================================== */
/*                          硬件初始化                                       */
/* ======================================================================== */

void CJMCU8118_Hardware_Init(void)
{
}

/* ======================================================================== */
/*                       I2C总线恢复                                         */
/* ======================================================================== */

static void I2C_BusRecovery(void)
{
    uint8_t i;
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    GPIO_InitStruct.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
    GPIO_InitStruct.Pull = GPIO_PULLUP;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

    for (i = 0; i < 9; i++)
    {
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_RESET);
        for (volatile int j = 0; j < 100; j++);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_6, GPIO_PIN_SET);
        for (volatile int j = 0; j < 100; j++);
    }

    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_RESET);
    for (volatile int j = 0; j < 100; j++);
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_SET);
    for (volatile int j = 0; j < 100; j++);

    GPIO_InitStruct.Pin = GPIO_PIN_6 | GPIO_PIN_7;
    GPIO_InitStruct.Mode = GPIO_MODE_AF_OD;
    GPIO_InitStruct.Pull = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);
}

/* ======================================================================== */
/*                      CCS811 I2C底层读写                                   */
/* ======================================================================== */

static HAL_StatusTypeDef CCS811_ReadReg(uint8_t reg, uint8_t *data)
{
    HAL_StatusTypeDef ret = HAL_I2C_Mem_Read(&hi2c1, CCS811_ADDR, reg,
                                             I2C_MEMADD_SIZE_8BIT, data, 1, 100);
    if (ret != HAL_OK) I2C_BusRecovery();
    return ret;
}

static HAL_StatusTypeDef CCS811_ReadMulti(uint8_t reg, uint8_t *data, uint8_t len)
{
    HAL_StatusTypeDef ret = HAL_I2C_Mem_Read(&hi2c1, CCS811_ADDR, reg,
                                             I2C_MEMADD_SIZE_8BIT, data, len, 100);
    if (ret != HAL_OK) I2C_BusRecovery();
    return ret;
}

static HAL_StatusTypeDef CCS811_WriteReg(uint8_t reg, uint8_t data)
{
    HAL_StatusTypeDef ret = HAL_I2C_Mem_Write(&hi2c1, CCS811_ADDR, reg,
                                              I2C_MEMADD_SIZE_8BIT, &data, 1, 100);
    if (ret != HAL_OK) I2C_BusRecovery();
    return ret;
}

static HAL_StatusTypeDef CCS811_WriteMulti(uint8_t reg, uint8_t *data, uint8_t len)
{
    HAL_StatusTypeDef ret = HAL_I2C_Mem_Write(&hi2c1, CCS811_ADDR, reg,
                                              I2C_MEMADD_SIZE_8BIT, data, len, 100);
    if (ret != HAL_OK) I2C_BusRecovery();
    return ret;
}

/* ======================================================================== */
/*                      CCS811 功能函数                                      */
/* ======================================================================== */

static HAL_StatusTypeDef CCS811_SoftReset(void)
{
    uint8_t resetKey[4] = {0x11, 0xE5, 0x72, 0x8A};
    return CCS811_WriteMulti(CCS811_REG_SW_RESET, resetKey, 4);
}

uint8_t CJMCU8118_ReadHWID(void)
{
    uint8_t hwId = 0;
    CCS811_ReadReg(CCS811_REG_HW_ID, &hwId);
    return hwId;
}

static HAL_StatusTypeDef CCS811_SetDriveMode(uint8_t mode)
{
    uint8_t value;
    HAL_StatusTypeDef status;

    status = CCS811_ReadReg(CCS811_REG_MEAS_MODE, &value);
    if (status != HAL_OK) return status;

    value &= ~(0x07 << 4);
    value |= (mode << 4);

    return CCS811_WriteReg(CCS811_REG_MEAS_MODE, value);
}

/**
 * @brief  设置环境补偿数据（温湿度传给CCS811）
 */
HAL_StatusTypeDef CJMCU8118_SetEnvironment(float humidity, float temperature)
{
    uint8_t envData[4];
    uint32_t rH, temp;

    if (temperature < -25.0f || temperature > 50.0f) return HAL_ERROR;
    if (humidity < 0.0f || humidity > 100.0f) return HAL_ERROR;

    /* 湿度编码 */
    rH = (uint32_t)(humidity * 1000);
    envData[0] = ((rH % 1000) / 100) > 7 ? (uint8_t)((rH / 1000 + 1) << 1) : (uint8_t)((rH / 1000) << 1);
    envData[1] = 0;
    if (((rH % 1000) / 100) > 2 && ((rH % 1000) / 100) < 8)
        envData[0] |= 1;

    /* 温度编码：加25℃偏移 */
    temp = (uint32_t)(temperature * 1000) + 25000;
    envData[2] = ((temp % 1000) / 100) > 7 ? (uint8_t)((temp / 1000 + 1) << 1) : (uint8_t)((temp / 1000) << 1);
    envData[3] = 0;
    if (((temp % 1000) / 100) > 2 && ((temp % 1000) / 100) < 8)
        envData[2] |= 1;

    return CCS811_WriteMulti(CCS811_REG_ENV_DATA, envData, 4);
}

static uint8_t CCS811_DataReady(void)
{
    uint8_t status;
    if (CCS811_ReadReg(CCS811_REG_STATUS, &status) != HAL_OK)
        return 0;
    return (status & CCS811_STATUS_DATA_RDY) ? 1 : 0;
}

/**
 * @brief  读取CCS811气体数据
 */
uint8_t CJMCU8118_ReadGas(uint16_t *eco2, uint16_t *tvoc)
{
    uint8_t data[4];

    if (!CCS811_DataReady())
        return CJMCU_ERR_DATA_RDY;

    if (CCS811_ReadMulti(CCS811_REG_ALG_RESULT, data, 4) != HAL_OK)
        return CJMCU_ERR_I2C;

    *eco2 = ((uint16_t)data[0] << 8) | data[1];
    *tvoc = ((uint16_t)data[2] << 8) | data[3];

    return CJMCU_OK;
}

/* ======================================================================== */
/*                      初始化                                               */
/* ======================================================================== */

uint8_t CJMCU8118_Init(void)
{
    uint8_t hwId;
    uint8_t status;

    /* WAKE已直接接GND，始终唤醒，无需操作 */

    /* 读取硬件ID */
    hwId = CJMCU8118_ReadHWID();
    if (hwId != 0x81)
        return CJMCU_ERR_HWID;

    /* 软件复位 */
    if (CCS811_SoftReset() != HAL_OK)
        return CJMCU_ERR_RESET;

    HAL_Delay(50);

    /* 检查APP_VALID */
    if (CCS811_ReadReg(CCS811_REG_STATUS, &status) != HAL_OK)
        return CJMCU_ERR_I2C;
    if (!(status & CCS811_STATUS_APP_VALID))
        return CJMCU_ERR_APP;

    /* 启动应用 */
    if (HAL_I2C_Master_Transmit(&hi2c1, CCS811_ADDR,
                                (uint8_t[]){CCS811_REG_APP_START}, 1, 100) != HAL_OK)
        return CJMCU_ERR_I2C;

    HAL_Delay(10);

    /* 设置每1秒采样 */
    if (CCS811_SetDriveMode(CCS811_MODE_1SEC) != HAL_OK)
        return CJMCU_ERR_I2C;

    /* WAKE已接GND，CCS811持续测量 */
    return CJMCU_OK;
}
