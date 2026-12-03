#include "interrupt.h"

uint16_t adc_buf[2];
uint16_t g_lux = 0;
float g_wind_level = 0.0f;

static uint16_t luxBuf[FILTER_SIZE];
static float windBuf[FILTER_SIZE];
static uint8_t filterIdx = 0;
static uint8_t filterCnt = 0;

static uint16_t Filter_Lux(void)
{
    uint32_t sum = 0;
    uint8_t i;
    for (i = 0; i < filterCnt; i++) sum += luxBuf[i];
    return (filterCnt > 0) ? (uint16_t)(sum / filterCnt) : 0;
}

static float Filter_Wind(void)
{
    float sum = 0;
    uint8_t i;
    for (i = 0; i < filterCnt; i++) sum += windBuf[i];
    return (filterCnt > 0) ? (sum / filterCnt) : 0.0f;
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if(htim->Instance == TIM3)
  {
  }
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef *hadc)
{
  if(hadc->Instance == ADC1)
  {
    uint16_t dr0 = adc_buf[0];
    float voltage0 = dr0 * (3.3f / 4096.0f);
    float R = voltage0 / (3.3f - voltage0) * 10000.0f;
    if (R <= 0) R = 1.0f;
    luxBuf[filterIdx] = (uint16_t)(40000.0f * powf(R, -0.6021f));

    uint16_t dr1 = adc_buf[1];
    float voltage1 = dr1 * (3.3f / 4096.0f);
    windBuf[filterIdx] = voltage1 * (30.0f / 3.3f);

    filterIdx = (filterIdx + 1) % FILTER_SIZE;
    if (filterCnt < FILTER_SIZE) filterCnt++;

    g_lux = Filter_Lux();
    g_wind_level = Filter_Wind();
  }
}

