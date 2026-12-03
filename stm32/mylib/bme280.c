#include "bme280.h"

static BME280_CalibData_t calib;

static HAL_StatusTypeDef BME280_ReadReg(uint8_t reg, uint8_t *data)
{
    return HAL_I2C_Mem_Read(&hi2c1, BME280_ADDR, reg,
                            I2C_MEMADD_SIZE_8BIT, data, 1, 100);
}

static HAL_StatusTypeDef BME280_ReadMulti(uint8_t reg, uint8_t *data, uint8_t len)
{
    return HAL_I2C_Mem_Read(&hi2c1, BME280_ADDR, reg,
                            I2C_MEMADD_SIZE_8BIT, data, len, 100);
}

static HAL_StatusTypeDef BME280_WriteReg(uint8_t reg, uint8_t data)
{
    return HAL_I2C_Mem_Write(&hi2c1, BME280_ADDR, reg,
                             I2C_MEMADD_SIZE_8BIT, &data, 1, 100);
}

static uint8_t BME280_ReadChipID(void)
{
    uint8_t id = 0;
    BME280_ReadReg(BME280_REG_CHIPID, &id);
    return id;
}

static HAL_StatusTypeDef BME280_SoftReset(void)
{
    return BME280_WriteReg(BME280_REG_SOFTRESET, BME280_SOFTRESET_KEY);
}

static HAL_StatusTypeDef BME280_ReadCalibration(void)
{
    uint8_t data[26];
    HAL_StatusTypeDef ret;

    ret = BME280_ReadMulti(0x88, data, 26);
    if (ret != HAL_OK) return ret;

    calib.dig_T1 = (uint16_t)(data[1] << 8) | data[0];
    calib.dig_T2 = (int16_t)((data[3] << 8) | data[2]);
    calib.dig_T3 = (int16_t)((data[5] << 8) | data[4]);
    calib.dig_P1 = (uint16_t)((data[7] << 8) | data[6]);
    calib.dig_P2 = (int16_t)((data[9] << 8) | data[8]);
    calib.dig_P3 = (int16_t)((data[11] << 8) | data[10]);
    calib.dig_P4 = (int16_t)((data[13] << 8) | data[12]);
    calib.dig_P5 = (int16_t)((data[15] << 8) | data[14]);
    calib.dig_P6 = (int16_t)((data[17] << 8) | data[16]);
    calib.dig_P7 = (int16_t)((data[19] << 8) | data[18]);
    calib.dig_P8 = (int16_t)((data[21] << 8) | data[20]);
    calib.dig_P9 = (int16_t)((data[23] << 8) | data[22]);

    return HAL_OK;
}

static float BME280_CalcTemperature(int32_t adc_T)
{
    int32_t var1, var2;

    var1 = ((((adc_T >> 3) - ((int32_t)calib.dig_T1 << 1))) * ((int32_t)calib.dig_T2)) >> 11;
    var2 = (((((adc_T >> 4) - ((int32_t)calib.dig_T1)) *
              ((adc_T >> 4) - ((int32_t)calib.dig_T1))) >> 12) *
            ((int32_t)calib.dig_T3)) >> 14;

    calib.t_fine = var1 + var2;
    return (float)((calib.t_fine * 5 + 128) >> 8) / 100.0f;
}

static float BME280_CalcPressure(int32_t adc_P)
{
    int64_t var1, var2, p;

    var1 = ((int64_t)calib.t_fine) - 128000;
    var2 = var1 * var1 * (int64_t)calib.dig_P6;
    var2 = var2 + ((var1 * (int64_t)calib.dig_P5) << 17);
    var2 = var2 + (((int64_t)calib.dig_P4) << 35);
    var1 = ((var1 * var1 * (int64_t)calib.dig_P3) >> 8) +
           ((var1 * (int64_t)calib.dig_P2) << 12);
    var1 = (((((int64_t)1) << 47) + var1)) * ((int64_t)calib.dig_P1) >> 33;

    if (var1 == 0) return 0.0f;

    p = 1048576 - adc_P;
    p = (((p << 31) - var2) * 3125) / var1;
    var1 = (((int64_t)calib.dig_P9) * (p >> 13) * (p >> 13)) >> 25;
    var2 = (((int64_t)calib.dig_P8) * p) >> 19;
    p = ((p + var1 + var2) >> 8) + (((int64_t)calib.dig_P7) << 4);

    return (float)p / 25600.0f;
}

uint8_t BME280_Init(void)
{
    uint8_t timeout = 100;

    if (BME280_ReadChipID() != BME280_CHIPID_VALUE)
        return 1;

    if (BME280_SoftReset() != HAL_OK)
        return 2;

    do {
        uint8_t status;
        BME280_ReadReg(BME280_REG_STATUS, &status);
        if (status & 0x01) HAL_Delay(1);
        else break;
    } while (--timeout);

    if (BME280_ReadCalibration() != HAL_OK)
        return 3;

    if (BME280_WriteReg(BME280_REG_CTRL_MEAS, 0x27) != HAL_OK)
        return 4;

    if (BME280_WriteReg(BME280_REG_CONFIG, 0xA0) != HAL_OK)
        return 5;

    HAL_Delay(100);
    return 0;
}

uint8_t BME280_Read(BME280_Data_t *data)
{
    uint8_t buf[6];
    int32_t adc_T, adc_P;

    if (BME280_ReadMulti(BME280_REG_PRESS_MSB, buf, 6) != HAL_OK)
        return 1;

    adc_P = ((int32_t)buf[0] << 12) | ((int32_t)buf[1] << 4) | ((int32_t)buf[2] >> 4);
    adc_T = ((int32_t)buf[3] << 12) | ((int32_t)buf[4] << 4) | ((int32_t)buf[5] >> 4);

    data->temperature = BME280_CalcTemperature(adc_T);
    data->pressure    = BME280_CalcPressure(adc_P);
    data->humidity    = 0.0f;

    return 0;
}
