/**
  ******************************************************************************
  * @file    dht11.c
  * @brief   DHT11 温湿度传感器驱动（关中断保证时序）
  ******************************************************************************
  */

#include "dht11.h"

/* ======================== GPIO操作 ======================== */
#define DHT_HIGH()   HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, GPIO_PIN_SET)
#define DHT_LOW()    HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, GPIO_PIN_RESET)
#define DHT_READ()   HAL_GPIO_ReadPin(DHT11_PORT, DHT11_PIN)

/* ======================== DWT微秒延时 ======================== */
static void DWT_Init(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static void DelayUs(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = us * (SystemCoreClock / 1000000);
    while ((DWT->CYCCNT - start) < ticks);
}

/* ======================== 等待引脚变化 ======================== */
static uint8_t WaitPin(GPIO_PinState level, uint32_t timeout_us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t ticks = timeout_us * (SystemCoreClock / 1000000);
    while (DHT_READ() != level)
    {
        if ((DWT->CYCCNT - start) >= ticks) return 1;
    }
    return 0;
}

/* ======================== GPIO方向切换 ======================== */
static void DHT_Init_InPut(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    GPIO_InitStruct.Pin   = DHT11_PIN;
    GPIO_InitStruct.Mode  = GPIO_MODE_INPUT;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DHT11_PORT, &GPIO_InitStruct);
}

static void DHT_Init_OutPut(void)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};
    GPIO_InitStruct.Pin   = DHT11_PIN;
    GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
    GPIO_InitStruct.Pull  = GPIO_NOPULL;
    GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(DHT11_PORT, &GPIO_InitStruct);
}

/* ======================== 初始化 ======================== */
void DHT11_Init(void)
{
    __HAL_RCC_GPIOB_CLK_ENABLE();
    DWT_Init();
    DHT_HIGH();
    DHT_Init_OutPut();
}

/* ======================== 读取一个bit ======================== */
static void DHT_ReleaseBus(void)
{
    DHT_Init_OutPut();
    DHT_HIGH();
}

static uint8_t DHT_ReadBit(uint8_t *bit)
{
    if (WaitPin(GPIO_PIN_SET, 100)) return 1;
    DelayUs(40);
    if (DHT_READ() == GPIO_PIN_SET)
    {
        if (WaitPin(GPIO_PIN_RESET, 100)) return 1;
        *bit = 1;
    }
    else
    {
        *bit = 0;
    }
    return 0;
}

/* ======================== 读取一个字节 ======================== */
static uint8_t DHT_ReadByte(uint8_t *data)
{
    uint8_t i, bit;
    *data = 0;
    for (i = 0; i < 8; i++)
    {
        *data <<= 1;
        if (DHT_ReadBit(&bit)) return 1;
        *data |= bit;
    }
    return 0;
}

/* ======================== 主接口 ======================== */
uint8_t DHT11_Read(float *temperature, float *humidity)
{
    uint8_t buffer[5];
    uint8_t i;

    /* 关闭中断，保证时序精确 */
    __disable_irq();

    /* 起始信号 */
    DHT_Init_OutPut();
    DHT_LOW();
    DelayUs(20000);   /* 拉低20ms */
    DHT_HIGH();
    DelayUs(30);      /* 拉高30us */
    DHT_Init_InPut();

    /* 等待DHT11响应 */
    if (WaitPin(GPIO_PIN_RESET, 200)) { DHT_ReleaseBus(); __enable_irq(); return 2; }
    if (WaitPin(GPIO_PIN_SET, 200))   { DHT_ReleaseBus(); __enable_irq(); return 2; }
    if (WaitPin(GPIO_PIN_RESET, 200)) { DHT_ReleaseBus(); __enable_irq(); return 2; }

    /* 读取40bit数据 */
    for (i = 0; i < 5; i++)
    {
        if (DHT_ReadByte(&buffer[i]))
        {
            DHT_ReleaseBus();
            __enable_irq();
            return 2;
        }
    }

    /* 恢复输出 */
    DHT_ReleaseBus();

    /* 开启中断 */
    __enable_irq();

    /* 校验 */
    if (buffer[4] != (buffer[0] + buffer[1] + buffer[2] + buffer[3]))
    {
        return 1;
    }

    if (buffer[0] == 0 || buffer[0] > 100 || buffer[2] > 60)
    {
        return 3;
    }

    *humidity    = (float)buffer[0] + (float)buffer[1] / 10.0f;
    *temperature = (float)buffer[2];
    return 0;
}
