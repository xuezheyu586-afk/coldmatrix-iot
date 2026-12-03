/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "adc.h"
#include "dma.h"
#include "i2c.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "cjmcu8118.h"
#include "tjc.h"
#include "bme280.h"
#include "dht11.h"
#include "interrupt.h"
#include <stdio.h>
#include <string.h>
#include "GPS.h"
#include "uart3_comm.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */
/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */
/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
static uint8_t ccsOk = 0;
static uint8_t bmeOk = 0;
static uint8_t gpsOk = 0;
static uint8_t dhtOk = 0;
static uint32_t lastSendToEsp = 0;
static uint32_t lastDeviceSyncToEsp = 0;
static volatile uint8_t wifiConnected = 0;
static volatile uint8_t aiStatus = 0;
static volatile uint8_t aiRiskLevel = 0;
static volatile uint8_t networkReady = 0;
static uint32_t lastEspDataTime = 0;
static uint8_t devCooling = 0;
static uint8_t devHeating = 0;
static uint8_t devVentilation = 0;
static uint8_t devLighting = 0;
static uint8_t devCompressor = 0;
static uint8_t devHumidifier = 0;
static char devNotifyMsg[24];
static uint8_t  devNotifyActive = 0;
typedef struct {
    uint8_t enabled;
    int32_t min_x100;
    int32_t max_x100;
    uint8_t action_id;
    uint8_t active;
} RuntimeThreshold_t;
static RuntimeThreshold_t runtimeThresholds[8];
static uint8_t thresholdDeviceActive[7];
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

static void Device_SetById(uint8_t device_id, uint8_t on, uint8_t notify)
{
    /* GB2312: 开=\xBF\xAA  关=\xB9\xD8  照明=\xD5\xD5\xC3\xF7  制冷=\xD6\xC6\xC0\xE4
       制热=\xD6\xC6\xC8\xC8  通风=\xBB\xBB\xC6\xF8  压缩=\xD1\xB9\xCB\xF5  加湿=\xBC\xD3\xCA\xAA */
    const char *state_text;
    const char *name;
    on = on ? 1 : 0;
    state_text = on ? "\xBF\xAA" : "\xB9\xD8";
    switch (device_id) {
        case 1:
            HAL_GPIO_WritePin(GPIOF, GPIO_PIN_1, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
            devLighting = on;
            name = "\xD5\xD5\xC3\xF7"; /* 照明 */
            break;
        case 2:
            HAL_GPIO_WritePin(GPIOF, GPIO_PIN_2, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
            devCooling = on;
            name = "\xD6\xC6\xC0\xE4"; /* 制冷 */
            break;
        case 3:
            HAL_GPIO_WritePin(GPIOF, GPIO_PIN_3, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
            devHeating = on;
            name = "\xD6\xC6\xC8\xC8"; /* 制热 */
            break;
        case 4:
            HAL_GPIO_WritePin(GPIOF, GPIO_PIN_4, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
            devVentilation = on;
            name = "\xBB\xBB\xC6\xF8"; /* 通风 */
            break;
        case 5:
            HAL_GPIO_WritePin(GPIOA, GPIO_PIN_11, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
            devCompressor = on;
            name = "\xD1\xB9\xCB\xF5"; /* 压缩 */
            break;
        case 6:
            HAL_GPIO_WritePin(GPIOA, GPIO_PIN_12, on ? GPIO_PIN_SET : GPIO_PIN_RESET);
            devHumidifier = on;
            name = "\xBC\xD3\xCA\xAA"; /* 加湿 */
            break;
        default:
            return;
    }
    UART3_SendDeviceStatus(device_id, on);
    if (notify) { sprintf(devNotifyMsg, "%s:%s", name, state_text); devNotifyActive = 1; }
}

static void Device_ReportAll(void)
{
    UART3_SendDeviceStatus(1, devLighting);
    UART3_SendDeviceStatus(2, devCooling);
    UART3_SendDeviceStatus(3, devHeating);
    UART3_SendDeviceStatus(4, devVentilation);
    UART3_SendDeviceStatus(5, devCompressor);
    UART3_SendDeviceStatus(6, devHumidifier);
}

static void Device_HandleSystemCtrl(uint8_t ctrl)
{
    switch (ctrl) {
        case 0x10: Device_SetById(3, 1, 1); break;
        case 0x11: Device_SetById(3, 0, 1); break;
        case 0x12: Device_SetById(2, 1, 1); break;
        case 0x13: Device_SetById(2, 0, 1); break;
        case 0x14: Device_SetById(4, 1, 1); break;
        case 0x15: Device_SetById(4, 0, 1); break;
        case 0x16: Device_SetById(1, 1, 1); break;
        case 0x17: Device_SetById(1, 0, 1); break;
        case 0x18: Device_SetById(5, 1, 1); break;
        case 0x19: Device_SetById(5, 0, 1); break;
        case 0x1A: Device_SetById(6, 1, 1); break;
        case 0x1B: Device_SetById(6, 0, 1); break;
        default: break;
    }
}

void UART3_OnThresholdConfig(const ThresholdConfigFrame_t *config)
{
    uint8_t valid;
    if (config == NULL) return;
    valid = (config->sensor_id > 0 && config->sensor_id < 8 &&
             config->min_x100 < config->max_x100 &&
             config->action_id >= 1 && config->action_id <= 6) ? 1 : 0;
    if (!valid) {
        UART3_SendThresholdAck(config->sensor_id, 0, config->enabled, config->action_id);
        return;
    }
    runtimeThresholds[config->sensor_id].enabled = config->enabled ? 1 : 0;
    runtimeThresholds[config->sensor_id].min_x100 = config->min_x100;
    runtimeThresholds[config->sensor_id].max_x100 = config->max_x100;
    runtimeThresholds[config->sensor_id].action_id = config->action_id;
    runtimeThresholds[config->sensor_id].active = 0;
    sprintf(devNotifyMsg, "TH%u->D%u", config->sensor_id, config->action_id);
    devNotifyActive = 1;
    UART3_SendThresholdAck(config->sensor_id, 1, config->enabled, config->action_id);
}

static int32_t SensorValueX100(const SensorFrame_t *f, uint8_t sensor_id)
{
    switch (sensor_id) {
        case 1: return f->temperature;
        case 2: return f->humidity;
        case 3: return (int32_t)f->eco2 * 100;
        case 4: return (int32_t)f->tvoc * 100;
        case 5: return (int32_t)f->pressure * 100;
        case 6: return (int32_t)f->lux * 100;
        case 7: return ((int32_t)f->wind * 100) / 1000;
        default: return 0;
    }
}

static void RuntimeThresholds_Apply(const SensorFrame_t *f)
{
    uint8_t i;
    uint8_t desired[7] = {0};
    for (i = 1; i < 8; i++) {
        RuntimeThreshold_t *th = &runtimeThresholds[i];
        int32_t value;
        uint8_t alarm;
        if (!th->enabled || th->action_id < 1 || th->action_id > 6) {
            th->active = 0;
            continue;
        }
        value = SensorValueX100(f, i);
        alarm = (value < th->min_x100 || value > th->max_x100) ? 1 : 0;
        th->active = alarm;
        if (alarm) desired[th->action_id] = 1;
    }
    for (i = 1; i <= 6; i++) {
        if (desired[i] != thresholdDeviceActive[i]) {
            thresholdDeviceActive[i] = desired[i];
            Device_SetById(i, desired[i], 1);
        }
    }
}

/* ======================== ϵͳ���� ======================== */
#define CLR_BG       0x0000
#define CLR_HEADER   0x0844
#define CLR_CARD     0x18E3
#define CLR_BORDER   0x39E7
#define CLR_LABEL    0xA514
#define CLR_MUTED    0x6B4D
#define CLR_TEMP     0x07FF
#define CLR_HUMI     0x5C7F
#define CLR_CO2      0xFDA0
#define CLR_VOC      0xFDA0
#define CLR_GREEN    0x07E0
#define CLR_YELLOW   0xFFE0
#define CLR_RED      0xF800
#define CLR_WHITE    0xFFFF
#define CLR_BLACK    0x0000
#define CLR_BLUE     0x001F
#define CLR_PRESSURE 0x83E0
#define CLR_LIGHT    0xFFE0
#define CLR_WIND     0x83FF
#define CLR_LVL_NORMAL  CLR_WHITE
#define CLR_LVL_GOOD    CLR_GREEN
#define CLR_LVL_WARN    CLR_YELLOW
#define CLR_LVL_DANGER  CLR_RED

#define CLR_PROGRESS  0x07E0
#define CLR_CONNECTING 0x07FF

/* ======================== ��������ֵ ======================== */
#define TEMP_NORMAL_LO  18.0f
#define TEMP_NORMAL_HI  28.0f
#define TEMP_GOOD_LO    10.0f
#define TEMP_GOOD_HI    35.0f
#define TEMP_WARN_LO     5.0f
#define TEMP_WARN_HI    40.0f
#define HUMI_NORMAL_LO  40.0f
#define HUMI_NORMAL_HI  70.0f
#define HUMI_GOOD_LO    30.0f
#define HUMI_GOOD_HI    80.0f
#define HUMI_WARN_LO    20.0f
#define HUMI_WARN_HI    90.0f
#define CO2_NORMAL_MAX   600
#define CO2_GOOD_MAX    1000
#define CO2_WARN_MAX    2000
#define VOC_NORMAL_MAX    65
#define VOC_GOOD_MAX     220
#define VOC_WARN_MAX     660
#define PRE_NORMAL_LO  990.0f
#define PRE_NORMAL_HI 1020.0f
#define PRE_GOOD_LO    970.0f
#define PRE_GOOD_HI   1040.0f
#define PRE_WARN_LO    950.0f
#define PRE_WARN_HI   1060.0f
#define LUX_NORMAL_LO   200
#define LUX_NORMAL_HI  1000
#define LUX_GOOD_LO     100
#define LUX_GOOD_HI    2000
#define LUX_WARN_LO      50
#define LUX_WARN_HI    3000
#define WIND_NORMAL_LO  0.3f
#define WIND_NORMAL_HI  0.6f
#define WIND_WARN_HI    1.0f

#define GAS_BUF_SIZE  5
#define UI_LAST_COUNT  32

static uint16_t eco2Buf[GAS_BUF_SIZE];
static uint16_t tvocBuf[GAS_BUF_SIZE];
static uint8_t  gasIdx = 0;
static uint8_t  gasCnt = 0;
static char lastBuf[UI_LAST_COUNT][48];
static uint16_t lastClr[UI_LAST_COUNT];
static uint8_t firstDraw = 1;
static uint8_t lastProgress = 0xFF;
static char aiAnalysisLast[256];

static uint16_t GetTempColor(float t) {
    if (t >= TEMP_NORMAL_LO && t <= TEMP_NORMAL_HI) return CLR_LVL_NORMAL;
    if (t >= TEMP_GOOD_LO   && t <= TEMP_GOOD_HI)   return CLR_LVL_GOOD;
    if (t >= TEMP_WARN_LO   && t <= TEMP_WARN_HI)   return CLR_LVL_WARN;
    return CLR_LVL_DANGER;
}
static uint16_t GetHumiColor(float h) {
    if (h >= HUMI_NORMAL_LO && h <= HUMI_NORMAL_HI) return CLR_LVL_NORMAL;
    if (h >= HUMI_GOOD_LO   && h <= HUMI_GOOD_HI)   return CLR_LVL_GOOD;
    if (h >= HUMI_WARN_LO   && h <= HUMI_WARN_HI)   return CLR_LVL_WARN;
    return CLR_LVL_DANGER;
}
static uint16_t GetCO2Color(uint16_t co2) {
    if (co2 <= CO2_NORMAL_MAX) return CLR_LVL_NORMAL;
    if (co2 <= CO2_GOOD_MAX)   return CLR_LVL_GOOD;
    if (co2 <= CO2_WARN_MAX)   return CLR_LVL_WARN;
    return CLR_LVL_DANGER;
}
static uint16_t GetVOCColor(uint16_t voc) {
    if (voc <= VOC_NORMAL_MAX) return CLR_LVL_NORMAL;
    if (voc <= VOC_GOOD_MAX)   return CLR_LVL_GOOD;
    if (voc <= VOC_WARN_MAX)   return CLR_LVL_WARN;
    return CLR_LVL_DANGER;
}

static void GasFilter_Add(uint16_t eco2, uint16_t tvoc) {
    eco2Buf[gasIdx] = eco2; tvocBuf[gasIdx] = tvoc;
    gasIdx = (gasIdx + 1) % GAS_BUF_SIZE;
    if (gasCnt < GAS_BUF_SIZE) gasCnt++;
}
static uint32_t GasFilter_GetAvgEco2(void) {
    uint32_t sum = 0; uint8_t i;
    for (i = 0; i < gasCnt; i++) sum += eco2Buf[i];
    return (gasCnt > 0) ? (sum / gasCnt) : 0;
}
static uint32_t GasFilter_GetAvgTvoc(void) {
    uint32_t sum = 0; uint8_t i;
    for (i = 0; i < gasCnt; i++) sum += tvocBuf[i];
    return (gasCnt > 0) ? (sum / gasCnt) : 0;
}

static void UI_UpdateText(uint8_t idx, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
                          const char *text, uint16_t color, uint16_t bg, uint8_t fontid,
                          uint8_t xcenter, uint8_t ycenter) {
    if (strcmp(text, lastBuf[idx]) != 0 || color != lastClr[idx]) {
        TJC_FillRect(x, y, w, h, bg);
        TJC_DrawStr(x, y, w, h, text, color, bg, fontid, xcenter, ycenter);
        strcpy(lastBuf[idx], text);
        lastClr[idx] = color;
    }
}

static void UI_UpdateAIAnalysis(const char *analysis)
{
    char line[34];
    size_t offset = 0;
    uint8_t row;
    /* 右侧面板宽度224px, 字体0: 中文约16px宽(2字节), ASCII约8px宽(1字节)
       每行像素预算: 224px, 折合最多14个中文(28字节)或28个ASCII(28字节)
       line[34]限制33字节, 留有安全余量 */
    if (analysis == NULL || strcmp(analysis, aiAnalysisLast) == 0) return;
    strncpy(aiAnalysisLast, analysis, sizeof(aiAnalysisLast) - 1);
    aiAnalysisLast[sizeof(aiAnalysisLast) - 1] = '\0';
    /* GB2312编码: ASCII(0x00-0x7F)=1字节, 汉字(0xA1-0xF7)=2字节 */
    for (row = 0; row < 9; row++) {
        size_t n = 0;
        uint16_t pixel_w = 0;  /* 当前行像素宽度累计 */
        /* 跳过行首的\r和\n */
        while (analysis[offset] == '\r' || analysis[offset] == '\n') offset++;
        while (analysis[offset] != '\0' && n < sizeof(line) - 1) {
            uint8_t b = (uint8_t)analysis[offset];
            size_t char_len;
            uint8_t  char_px;   /* 该字符占用的像素宽度 */
            /* \r \n 作为换行符，结束当前行 */
            if (b == '\r' || b == '\n') {
                offset++;
                /* 跳过连续的\r\n */
                while (analysis[offset] == '\r' || analysis[offset] == '\n') offset++;
                break;
            }
            if (b < 0x80) {
                char_len = 1; char_px = 8;   /* ASCII: 约8px */
            } else if (b >= 0xA1 && b <= 0xF7) {
                char_len = 2; char_px = 16;  /* GB2312汉字: 约16px */
            } else {
                char_len = 1; char_px = 8;   /* fallback */
            }
            if (analysis[offset + char_len - 1] == '\0') break;
            /* 超出像素宽度预算则换行 */
            if ((uint16_t)(pixel_w + char_px) > 220U) break;
            if (n + char_len >= sizeof(line) - 1) break;
            memcpy(&line[n], &analysis[offset], char_len);
            n += char_len;
            offset += char_len;
            pixel_w = (uint16_t)(pixel_w + char_px);
        }
        line[n] = '\0';
        /* 右侧面板: x=250, y=122+row*16, w=224 */
        UI_UpdateText((uint8_t)(15 + row), 250, (uint16_t)(122 + row * 16),
                      224, 16, line, n ? CLR_WHITE : CLR_MUTED, CLR_CARD, 0, 0, 0);
        if (analysis[offset] == '\0') {
            for (row++; row < 9; row++) {
                UI_UpdateText((uint8_t)(15 + row), 250, (uint16_t)(122 + row * 16),
                              224, 16, "", CLR_MUTED, CLR_CARD, 0, 0, 0);
            }
            break;
        }
    }
}

static void ShowInitScreen(const char *status, uint16_t statusColor, uint8_t progress) {
    if (progress != lastProgress) {
        uint16_t fillWidth = (uint16_t)(((uint32_t)380 * progress) / 100);
        if (fillWidth > 0) {
            TJC_FillRect(50, 220, fillWidth, 18, CLR_PROGRESS);
        }
        lastProgress = progress;
    }
    TJC_FillRect(30, 100, 420, 70, CLR_BG);
    TJC_DrawStr(30, 110, 420, 50, status, statusColor, CLR_BG, 0, 1, 1);
    TJC_DoEvents();
}

static void ShowInitFull(const char *title, const char *subtitle, const char *status, uint16_t statusColor, uint8_t progress) {
    TJC_ClearScreen();
    TJC_FillRect(0, 0, 480, 272, CLR_BG);
    TJC_DrawStr(30, 20, 420, 50, title, CLR_WHITE, CLR_BG, 0, 1, 1);
    if (subtitle && subtitle[0]) {
        TJC_DrawStr(30, 70, 420, 40, subtitle, 0x07FF, CLR_BG, 0, 1, 1);
    }
    TJC_DrawStr(30, 120, 420, 60, status, statusColor, CLR_BG, 0, 1, 1);
    TJC_FillRect(50, 220, 380, 18, CLR_CARD);
    if (progress > 0) {
        uint16_t fillWidth = (uint16_t)(((uint32_t)380 * progress) / 100);
        TJC_FillRect(50, 220, fillWidth, 18, CLR_PROGRESS);
    }
    lastProgress = progress;
    TJC_DoEvents();
}

/* ================================================================
 * NEW ShowPage_All - ������Ƶ���Ļ����
 * ���(0-239): ���л�������������
 * �ұ�(242-479): AI����״̬�ͷ�����Ϣ
 *
 * ���������ַ���ʹ��GB2312�����\xHHת�����У�
 * ȷ����TJC��������GB2312�ֿ���ݡ�
 * ================================================================ */

static void ShowPage_All(BME280_Data_t *bme, CJMCU8118_Data_t *gas) {
    char t[72], ct[16], dt[16];
    uint16_t aE = (uint16_t)GasFilter_GetAvgEco2(), aT = (uint16_t)GasFilter_GetAvgTvoc();
    uint8_t i;
    (void)gas;

    if (firstDraw) {
        for (i = 0; i < UI_LAST_COUNT; i++) { lastBuf[i][0] = '\0'; lastClr[i] = 0xFFFF; }
        TJC_ClearScreen();
        TJC_FillRect(0, 0, 480, 272, CLR_BG);

        /* ===== ����״̬�� (y=0-23, h=24) ===== */
        TJC_FillRect(0, 0, 480, 24, CLR_HEADER);
        /* ϵͳ���� */       TJC_DrawStr(4,  3, 120, 18, "\xBB\xB7\xBE\xB3\xBC\xE0\xB2\xE2\xCF\xB5\xCD\xB3", CLR_WHITE, CLR_HEADER, 0, 0, 0);
        /* AI״̬��ǩ */      TJC_DrawStr(130, 3, 30, 18, "AI:", CLR_MUTED, CLR_HEADER, 0, 0, 0);
        /* AI״ֵ̬(��̬) */  TJC_DrawStr(156, 3, 60, 18, "\xBE\xCD\xD0\xF7", CLR_GREEN, CLR_HEADER, 0, 0, 0);
        /* ����״̬��ǩ */    TJC_DrawStr(220, 3, 30, 18, "WiFi:", CLR_MUTED, CLR_HEADER, 0, 0, 0);
        /* ����״ֵ̬(��̬) */TJC_DrawStr(248, 3, 50, 18, "\xB5\xC8\xB4\xFD\xD6\xD0", CLR_YELLOW, CLR_HEADER, 0, 0, 0);
        /* GPS����(��̬) */   TJC_DrawStr(300, 3, 100, 18, "--,--", CLR_MUTED, CLR_HEADER, 0, 0, 0);
        /* ʱ��(��̬) */      TJC_DrawStr(408, 3, 68, 18, "--:--:--", CLR_TEMP, CLR_HEADER, 0, 1, 0);

        /* ===== �ָ��� ===== */
        TJC_DrawLine(0, 24, 479, 24, CLR_BORDER);
        TJC_DrawLine(240, 24, 240, 271, CLR_BORDER); /* ���ҷֽ��� */

        /* ================================================================
         * 左侧面板 (x:0-239) - 环境数据(压缩并排) + 设备状态
         * ================================================================ */

        /* --- 第1行: 温度 (x:2-117, y:28-70, h:43) | 湿度 (x:122-237) --- */
        TJC_FillRect(2, 28, 116, 43, CLR_CARD);
        TJC_DrawLine(2, 28, 117, 28, CLR_TEMP);
        TJC_DrawLine(2, 28, 2, 70, CLR_BORDER);
        TJC_DrawLine(117, 28, 117, 70, CLR_BORDER);
        TJC_DrawLine(2, 70, 117, 70, CLR_BORDER);
        TJC_DrawStr(6, 30, 50, 14, "\xCE\xC2\xB6\xC8", CLR_LABEL, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(6, 48, 106, 18, "--.-", CLR_WHITE, CLR_CARD, 0, 0, 0);

        TJC_FillRect(122, 28, 116, 43, CLR_CARD);
        TJC_DrawLine(122, 28, 237, 28, CLR_HUMI);
        TJC_DrawLine(122, 28, 122, 70, CLR_BORDER);
        TJC_DrawLine(237, 28, 237, 70, CLR_BORDER);
        TJC_DrawLine(122, 70, 237, 70, CLR_BORDER);
        TJC_DrawStr(126, 30, 50, 14, "\xCA\xAA\xB6\xC8", CLR_LABEL, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(126, 48, 106, 18, "--.-", CLR_WHITE, CLR_CARD, 0, 0, 0);

        /* --- 第2行: CO2 (x:2-117, y:73-113, h:41) | VOC (x:122-237) --- */
        TJC_FillRect(2, 73, 116, 41, CLR_CARD);
        TJC_DrawLine(2, 73, 117, 73, CLR_CO2);
        TJC_DrawLine(2, 73, 2, 113, CLR_BORDER);
        TJC_DrawLine(117, 73, 117, 113, CLR_BORDER);
        TJC_DrawLine(2, 113, 117, 113, CLR_BORDER);
        TJC_DrawStr(6, 75, 50, 12, "CO2", CLR_LABEL, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(6, 89, 106, 16, "---", CLR_WHITE, CLR_CARD, 0, 1, 0);

        TJC_FillRect(122, 73, 116, 41, CLR_CARD);
        TJC_DrawLine(122, 73, 237, 73, CLR_VOC);
        TJC_DrawLine(122, 73, 122, 113, CLR_BORDER);
        TJC_DrawLine(237, 73, 237, 113, CLR_BORDER);
        TJC_DrawLine(122, 113, 237, 113, CLR_BORDER);
        TJC_DrawStr(126, 75, 50, 12, "VOC", CLR_LABEL, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(126, 89, 106, 16, "---", CLR_WHITE, CLR_CARD, 0, 1, 0);

        /* --- 第3行: 气压 (x:2-117, y:116-156, h:41) | 光照 (x:122-237) --- */
        TJC_FillRect(2, 116, 116, 41, CLR_CARD);
        TJC_DrawLine(2, 116, 117, 116, CLR_PRESSURE);
        TJC_DrawLine(2, 116, 2, 156, CLR_BORDER);
        TJC_DrawLine(117, 116, 117, 156, CLR_BORDER);
        TJC_DrawLine(2, 156, 117, 156, CLR_BORDER);
        TJC_DrawStr(6, 118, 50, 12, "\xC6\xF8\xD1\xB9", CLR_LABEL, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(6, 132, 106, 16, "---", CLR_WHITE, CLR_CARD, 0, 1, 0);

        TJC_FillRect(122, 116, 116, 41, CLR_CARD);
        TJC_DrawLine(122, 116, 237, 116, CLR_LIGHT);
        TJC_DrawLine(122, 116, 122, 156, CLR_BORDER);
        TJC_DrawLine(237, 116, 237, 156, CLR_BORDER);
        TJC_DrawLine(122, 156, 237, 156, CLR_BORDER);
        TJC_DrawStr(126, 118, 50, 12, "\xB9\xE2\xD5\xD5", CLR_LABEL, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(126, 132, 106, 16, "---", CLR_WHITE, CLR_CARD, 0, 1, 0);

        /* --- 第4行: GPS (x:2-237, y:159-188, h:30) --- */
        TJC_FillRect(2, 159, 236, 30, CLR_CARD);
        TJC_DrawLine(2, 159, 237, 159, CLR_BLUE);
        TJC_DrawLine(2, 159, 2, 188, CLR_BORDER);
        TJC_DrawLine(237, 159, 237, 188, CLR_BORDER);
        TJC_DrawLine(2, 188, 237, 188, CLR_BORDER);
        TJC_DrawStr(6, 161, 40, 12, "GPS", CLR_LABEL, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(6, 175, 226, 16, "--,--", CLR_WHITE, CLR_CARD, 0, 1, 0);

        /* --- 底部: 设备状态 (x:2-237, y:191-271, h:81) --- */
        TJC_FillRect(2, 191, 236, 81, CLR_CARD);
        TJC_DrawLine(2, 191, 237, 191, CLR_GREEN);
        TJC_DrawLine(2, 191, 2, 271, CLR_BORDER);
        TJC_DrawLine(237, 191, 237, 271, CLR_BORDER);
        TJC_DrawLine(2, 271, 237, 271, CLR_BORDER);
        TJC_DrawStr(6, 193, 80, 16, "\xC9\xE8\xB1\xB8\xD7\xB4\xCC\xAC", CLR_LABEL, CLR_CARD, 0, 0, 0);
        /* Row1 */ TJC_DrawStr(8,  215, 50, 14, "\xD6\xC6\xC0\xE4:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(86, 215, 50, 14, "\xD6\xC6\xC8\xC8:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(164,215, 50, 14, "\xBB\xBB\xC6\xF8:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        /* Row2 */ TJC_DrawStr(8,  239, 50, 14, "\xD5\xD5\xC3\xF7:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(86, 239, 50, 14, "\xD1\xB9\xCB\xF5:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(164,239, 50, 14, "\xBC\xD3\xCA\xAA:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        /* Vals */  TJC_DrawStr(50, 215, 30, 14, "\xB9\xD8", CLR_RED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(128,215, 30, 14, "\xB9\xD8", CLR_RED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(206,215, 30, 14, "\xB9\xD8", CLR_RED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(50, 239, 30, 14, "\xB9\xD8", CLR_RED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(128,239, 30, 14, "\xB9\xD8", CLR_RED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(206,239, 30, 14, "\xB9\xD8", CLR_RED, CLR_CARD, 0, 0, 0);

        /* ================================================================
         * �Ҳ���� (x:242-479) - AI����״̬�ͷ�����Ϣ
         * ================================================================ */

        /* AI�������� */
        TJC_FillRect(244, 28, 234, 24, CLR_HEADER);
        TJC_DrawStr(248, 31, 226, 18, "AI\xD6\xC7\xC4\xDC\xB7\xD6\xCE\xF6  DeepSeek", CLR_BLUE, CLR_HEADER, 0, 0, 0);

        /* AI״̬�� */
        TJC_DrawStr(250, 56, 40, 16, "\xD7\xB4\xCC\xAC:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(290, 56, 80, 16, "\xBE\xCD\xD0\xF7", CLR_GREEN, CLR_CARD, 0, 0, 0);

        /* ���յȼ��� */
        TJC_DrawStr(250, 76, 40, 16, "\xB7\xE7\xCF\xD5:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(290, 76, 80, 16, "\xB0\xB2\xC8\xAB", CLR_GREEN, CLR_CARD, 0, 0, 0);

        /* ����״̬�� */
        TJC_DrawStr(250, 96, 40, 16, "\xCD\xF8\xC2\xE7:", CLR_MUTED, CLR_CARD, 0, 0, 0);
        TJC_DrawStr(290, 96, 80, 16, "\xB5\xC8\xB4\xFD\xD6\xD0", CLR_YELLOW, CLR_CARD, 0, 0, 0);

        /* ģ����Ϣ�� */
        TJC_DrawStr(370, 56, 100, 16, "DeepSeek V3", CLR_MUTED, CLR_CARD, 0, 1, 0);

        /* �ָ��� */
        TJC_FillRect(248, 118, 226, 1, CLR_BORDER);

        /* AI�����ı����� (y:122-268, Լ9�� x 16px) */
        TJC_DrawStr(250, 122, 224, 16, "\xB5\xC8\xB4\xFD AI \xB7\xD6\xCE\xF6...", CLR_MUTED, CLR_CARD, 0, 0, 0);
        for (uint8_t r = 1; r < 9; r++) {
            TJC_DrawStr(250, (uint16_t)(122 + r * 16), 224, 16, "", CLR_WHITE, CLR_CARD, 0, 0, 0);
        }

        TJC_DoEvents();
        firstDraw = 0;
    }

    /* ================================================================
     * ��̬�������� (ÿ֡����)
     * ================================================================ */

    /* --- ����״̬����̬���� --- */
    UART3_GetClockText(dt, ct);
    UI_UpdateText(0, 408, 3, 68, 18, ct,
                  UART3_TimeIsValid() ? CLR_TEMP : CLR_MUTED, CLR_HEADER, 0, 1, 0);

    /* AI״̬ (header) */
    {
        const char *s; uint16_t c;
        switch (aiStatus) {
            case 0: s = "\xBE\xCD\xD0\xF7";   c = CLR_GREEN;  break;
            case 1: s = "\xB7\xD6\xCE\xF6\xD6\xD0"; c = CLR_YELLOW; break;
            case 2: s = "\xC8\xB7\xC8\xCF\xD6\xD0"; c = CLR_BLUE;   break;
            case 3: s = "\xD2\xEC\xB3\xA3";   c = CLR_RED;    break;
            default:s = "--";                  c = CLR_MUTED;  break;
        }
        UI_UpdateText(1, 156, 3, 60, 18, s, c, CLR_HEADER, 0, 0, 0);
    }

    /* ����״̬ (header) */
    UI_UpdateText(2, 248, 3, 50, 18,
                  networkReady ? "\xD2\xD1\xC1\xAC\xBD\xD3" : "\xB6\xCF\xBF\xAA",
                  networkReady ? CLR_GREEN : CLR_RED, CLR_HEADER, 0, 0, 0);

    /* GPS���� (header) */
    if (!gpsOk) {
        UI_UpdateText(9, 300, 3, 100, 18, "GPS\xB4\xAB\xB8\xD0\xC6\xF7\xD2\xEC\xB3\xA3", CLR_RED, CLR_HEADER, 0, 0, 0);
    } else if (g_gps_valid) {
        sprintf(t, "%.4f,%.4f", g_lat, g_lon);
        UI_UpdateText(9, 300, 3, 100, 18, t, CLR_WHITE, CLR_HEADER, 0, 0, 0);
    } else {
        UI_UpdateText(9, 300, 3, 100, 18, "GPS\xB5\xC8\xB4\xFD\xD6\xD0...", CLR_YELLOW, CLR_HEADER, 0, 0, 0);
    }

    /* ================================================================
     * ������ - �������ݶ�̬����
     * ================================================================ */

    /* �¶� */
    sprintf(t, "%.1f", bme->temperature);
    if (!bmeOk) strcpy(t, "\xCE\xDE\xCA\xFD\xBE\xDD");
    UI_UpdateText(3, 6, 48, 106, 18, t,
                  bmeOk ? GetTempColor(bme->temperature) : CLR_RED, CLR_CARD, 0, 0, 0);

    /* ʪ�� */
    sprintf(t, "%.1f", bme->humidity);
    if (!dhtOk) strcpy(t, "\xCE\xDE\xCA\xFD\xBE\xDD");
    UI_UpdateText(4, 126, 48, 106, 18, t,
                  dhtOk ? GetHumiColor(bme->humidity) : CLR_RED, CLR_CARD, 0, 0, 0);

    /* CO2 */
    sprintf(t, "%d", aE);
    if (!ccsOk) strcpy(t, "\xCE\xDE\xCA\xFD\xBE\xDD");
    UI_UpdateText(5, 6, 89, 106, 16, t,
                  ccsOk ? GetCO2Color(aE) : CLR_RED, CLR_CARD, 0, 1, 0);

    /* VOC */
    sprintf(t, "%d", aT);
    if (!ccsOk) strcpy(t, "\xCE\xDE\xCA\xFD\xBE\xDD");
    UI_UpdateText(6, 126, 89, 106, 16, t,
                  ccsOk ? GetVOCColor(aT) : CLR_RED, CLR_CARD, 0, 1, 0);

    /* ��ѹ */
    sprintf(t, "%.0f", bme->pressure);
    if (!bmeOk) strcpy(t, "\xCE\xDE\xCA\xFD\xBE\xDD");
    UI_UpdateText(7, 6, 132, 106, 16, t,
                  bmeOk ? CLR_WHITE : CLR_RED, CLR_CARD, 0, 1, 0);

    /* ���� */
    sprintf(t, "%d", g_lux);
    UI_UpdateText(8, 126, 132, 106, 16, t, CLR_WHITE, CLR_CARD, 0, 1, 0);

    /* GPS (左下角) */
    if (g_gps_valid) {
        sprintf(t, "%.4f,%.4f", g_lat, g_lon);
        UI_UpdateText(13, 6, 175, 226, 16, t, CLR_WHITE, CLR_CARD, 0, 1, 0);
    } else {
        UI_UpdateText(13, 6, 175, 226, 16, "\xCE\xDE\xD0\xC5\xBA\xC5", CLR_RED, CLR_CARD, 0, 1, 0);
    }

    /* ===== 设备状态动态更新 ===== */
    UI_UpdateText(24, 50, 215, 30, 14,
                  devCooling ? "\xBF\xAA" : "\xB9\xD8",
                  devCooling ? CLR_GREEN : CLR_RED, CLR_CARD, 0, 0, 0);
    UI_UpdateText(25, 128,215, 30, 14,
                  devHeating ? "\xBF\xAA" : "\xB9\xD8",
                  devHeating ? CLR_GREEN : CLR_RED, CLR_CARD, 0, 0, 0);
    UI_UpdateText(26, 206,215, 30, 14,
                  devVentilation ? "\xBF\xAA" : "\xB9\xD8",
                  devVentilation ? CLR_GREEN : CLR_RED, CLR_CARD, 0, 0, 0);
    UI_UpdateText(27, 50, 239, 30, 14,
                  devLighting ? "\xBF\xAA" : "\xB9\xD8",
                  devLighting ? CLR_GREEN : CLR_RED, CLR_CARD, 0, 0, 0);
    UI_UpdateText(28, 128,239, 30, 14,
                  devCompressor ? "\xBF\xAA" : "\xB9\xD8",
                  devCompressor ? CLR_GREEN : CLR_RED, CLR_CARD, 0, 0, 0);
    UI_UpdateText(29, 206,239, 30, 14,
                  devHumidifier ? "\xBF\xAA" : "\xB9\xD8",
                  devHumidifier ? CLR_GREEN : CLR_RED, CLR_CARD, 0, 0, 0);

    /* ================================================================
     * �Ҳ���� - AI״̬�ͷ�����̬����
     * ================================================================ */

    /* AI״̬(�����) */
    {
        const char *s; uint16_t c;
        switch (aiStatus) {
            case 0: s = "\xBE\xCD\xD0\xF7";   c = CLR_GREEN;  break;
            case 1: s = "\xB7\xD6\xCE\xF6\xD6\xD0"; c = CLR_YELLOW; break;
            case 2: s = "\xC8\xB7\xC8\xCF\xD6\xD0"; c = CLR_BLUE;   break;
            case 3: s = "\xD2\xEC\xB3\xA3";   c = CLR_RED;    break;
            default:s = "--";                  c = CLR_MUTED;  break;
        }
        UI_UpdateText(10, 290, 56, 80, 16, s, c, CLR_CARD, 0, 0, 0);
    }

    /* ���յȼ� */
    {
        const char *s; uint16_t c;
        switch (aiRiskLevel) {
            case 0: s = "\xB0\xB2\xC8\xAB";   c = CLR_GREEN;  break;
            case 1: s = "\xBE\xAF\xB8\xE6";   c = CLR_YELLOW; break;
            case 2: s = "\xCE\xA3\xCF\xD5!";   c = CLR_RED;    break;
            default:s = "---";                 c = CLR_MUTED;  break;
        }
        UI_UpdateText(11, 290, 76, 80, 16, s, c, CLR_CARD, 0, 0, 0);
    }

    /* ����״̬(�����) */
    UI_UpdateText(14, 290, 96, 80, 16,
                  networkReady ? "\xD2\xD1\xC1\xAC\xBD\xD3" : "\xB6\xCF\xBF\xAA",
                  networkReady ? CLR_GREEN : CLR_RED, CLR_CARD, 0, 0, 0);

    /* AI分析文本 + 设备变更通知 */
    {
        if (devNotifyActive) {
            uint8_t r;
            /* 直接用填充矩形彻底清除AI文本区域(绕过缓存) */
            TJC_FillRect(248, 120, 228, 150, CLR_CARD);
            /* 通知标题 */
            TJC_DrawStr(250, 130, 224, 20,
                        "--- \xC9\xE8\xB1\xB8\xCD\xA8\xD6\xAA ---", CLR_YELLOW, CLR_CARD, 0, 1, 0);
            /* 通知内容 */
            TJC_DrawStr(250, 155, 224, 20, devNotifyMsg, CLR_WHITE, CLR_CARD, 0, 1, 0);
            /* 清除UI缓存，确保下次AI文本能正常刷新 */
            for (r = 15; r < 24; r++) { lastBuf[r][0] = '\0'; lastClr[r] = 0xFFFF; }
        }
        {
            char analysis[256];
            /* 优先使用CMD_DISPLAY_TEXT收到的完整文本 */
            if (UART3_GetDisplayText(analysis, sizeof(analysis)) && analysis[0]) {
                UI_UpdateAIAnalysis(analysis);
                devNotifyActive = 0; /* 新AI文本到达，清除通知 */
            }
            /* 否则使用CMD_AI_ANALYSIS片段拼接 */
            else if (UART3_GetAIAnalysis(analysis, sizeof(analysis)) && analysis[0]) {
                UI_UpdateAIAnalysis(analysis);
                devNotifyActive = 0;
            }
        }
    }
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_DMA_Init();
  MX_I2C1_Init();
  MX_USART1_UART_Init();
  MX_I2C2_Init();
  MX_ADC1_Init();
  MX_TIM3_Init();
  MX_USART2_UART_Init();
  MX_USART3_UART_Init();
  /* USER CODE BEGIN 2 */
  CJMCU8118_Data_t gasData; BME280_Data_t bmeData = {0};
  uint8_t initResult, bmeResult;
  uint32_t lastRead=0, lastUpdate=0, lastDhtRead=0;
  float dhtHumiSaved=0.0f;
  float dhtTempSaved=0.0f;
  CJMCU8118_Hardware_Init();
  HAL_UART_Receive_IT(&huart2, &uart_rx, 1);
  UART3_Comm_Init();
  HAL_TIM_Base_Start_IT(&htim3);
  HAL_ADC_Start_DMA(&hadc1, (uint32_t*)adc_buf, 2);

  TJC_Init(); lastProgress = 0xFF;

  ShowInitFull("\xCF\xB5\xCD\xB3\xC6\xF4\xB6\xAF", "", "\xD5\xFD\xD4\xDA\xB3\xF5\xCA\xBC\xBB\xAF", CLR_CONNECTING, 0);
  for (uint8_t p=1; p<=25; p++) { ShowInitScreen("\xD5\xFD\xD4\xDA\xB3\xF5\xCA\xBC\xBB\xAF", CLR_CONNECTING, p); HAL_Delay(18); }
  ShowInitFull("WiFi", "K80 2.4GHz", "\xD5\xFD\xD4\xDA\xC1\xAC\xBD\xD3\xCD\xF8\xC2\xE7\x2E\x2E\x2E", CLR_CONNECTING, 25);
  for (uint8_t p=26; p<=50; p++) { ShowInitScreen("\xD5\xFD\xD4\xDA\xC1\xAC\xBD\xD3\xCD\xF8\xC2\xE7\x2E\x2E\x2E", CLR_CONNECTING, p); HAL_Delay(18); }
  ShowInitFull("WiFi", "K80 2.4GHz", "\xC1\xAC\xBD\xD3\xB3\xC9\xB9\xA6\x21", CLR_GREEN, 52); HAL_Delay(300);
  ShowInitFull("AI \xC4\xA3\xD0\xCD", "DEEPSEEK", "\xBC\xD3\xD4\xD8\xC4\xA3\xD0\xCD\x2E\x2E\x2E", CLR_CONNECTING, 52);
  for (uint8_t p=53; p<=72; p++) { ShowInitScreen("\xBC\xD3\xD4\xD8\xC4\xA3\xD0\xCD\x2E\x2E\x2E", CLR_CONNECTING, p); HAL_Delay(18); }
  ShowInitFull("AI \xC4\xA3\xD0\xCD", "DEEPSEEK", "\xBC\xD3\xD4\xD8\xB3\xC9\xB9\xA6\x21", CLR_GREEN, 74); HAL_Delay(200);
  initResult = CJMCU8118_Init(); if (initResult==CJMCU_OK) ccsOk=1;
  bmeResult = BME280_Init(); if (bmeResult==0) bmeOk=1;
  DHT11_Init(); gpsOk=1;
  ShowInitFull("\xB4\xAB\xB8\xD0\xC6\xF7", "", "\xB3\xF5\xCA\xBC\xBB\xAF", CLR_GREEN, 90);
  for (uint8_t p=91; p<=100; p++) { ShowInitScreen("\xB4\xAB\xB8\xD0\xC6\xF7\xB3\xF5\xCA\xBC\xBB\xAF", CLR_GREEN, p); HAL_Delay(12); }
  TJC_ClearScreen(); firstDraw = 1;
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    parseGpsBuffer();
    if (HAL_GetTick()-lastRead >= 100) {
      lastRead = HAL_GetTick();
      if (bmeOk) BME280_Read(&bmeData);
      if (HAL_GetTick()-lastDhtRead >= 1000) {
        lastDhtRead = HAL_GetTick();
        float dt,dh; if (DHT11_Read(&dt,&dh)==0) { dhtTempSaved=dt; dhtHumiSaved=dh; dhtOk=1; }
      }
      if (dhtOk) { bmeData.humidity = dhtHumiSaved; bmeData.temperature = dhtTempSaved; }
      uint16_t re,rt; if (CJMCU8118_ReadGas(&re,&rt)==CJMCU_OK) { GasFilter_Add(re,rt); gasData.eCO2=re; gasData.TVOC=rt; }
    }
    if (HAL_GetTick()-lastSendToEsp >= 1000) {
      lastSendToEsp = HAL_GetTick();
      SensorFrame_t f; f.temperature=(int16_t)(bmeData.temperature*100); f.humidity=(uint16_t)(bmeData.humidity*100);
      f.pressure=(uint16_t)bmeData.pressure; f.eco2=(uint16_t)GasFilter_GetAvgEco2(); f.tvoc=(uint16_t)GasFilter_GetAvgTvoc();
      f.lux=g_lux; f.wind=(uint16_t)(g_wind_level*1000); f.latitude=(int32_t)(g_lat*10000); f.longitude=(int32_t)(g_lon*10000);
      RuntimeThresholds_Apply(&f);
      UART3_SendSensorData(&f); networkReady = (HAL_GetTick()-lastEspDataTime < 5000) ? 1 : 0;
      if (HAL_GetTick()-lastDeviceSyncToEsp >= 2000) {
        lastDeviceSyncToEsp = HAL_GetTick();
        Device_ReportAll();
      }
    }
    UART3_ProcessReceived();
    if (uart3_data_received) { uart3_data_received = 0; lastEspDataTime = HAL_GetTick(); }
    if (uart3_ai_status_pending) { uart3_ai_status_pending=0; aiStatus=uart3_ai_status.status; aiRiskLevel=uart3_ai_status.risk_level; }
    if (uart3_sys_ctrl_pending) {
        uint8_t ctrl = uart3_sys_ctrl_type;
        uart3_sys_ctrl_pending = 0;
        lastEspDataTime = HAL_GetTick();
        Device_HandleSystemCtrl(ctrl);
    }
    if (HAL_GetTick()-lastUpdate >= 33) { lastUpdate=HAL_GetTick(); ShowPage_All(&bmeData, &gasData); }
    HAL_Delay(10);
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};
  RCC_PeriphCLKInitTypeDef PeriphClkInit = {0};

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.HSEPredivValue = RCC_HSE_PREDIV_DIV1;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLMUL = RCC_PLL_MUL9;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_2) != HAL_OK)
  {
    Error_Handler();
  }
  PeriphClkInit.PeriphClockSelection = RCC_PERIPHCLK_ADC;
  PeriphClkInit.AdcClockSelection = RCC_ADCPCLK2_DIV6;
  if (HAL_RCCEx_PeriphCLKConfig(&PeriphClkInit) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
