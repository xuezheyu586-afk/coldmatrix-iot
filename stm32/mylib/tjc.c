#include "tjc.h"

extern UART_HandleTypeDef huart1;
static char cmd_buf[128];

void TJC_Init(void)
{
    HAL_Delay(1000);
    TJC_SendCommand("rest");
    HAL_Delay(3000);
    TJC_ClearScreen();
}

void TJC_SendCommand(const char *cmd)
{
    uint8_t end[3] = {0xFF, 0xFF, 0xFF};
    HAL_UART_Transmit(&huart1, (uint8_t *)cmd, strlen(cmd), 100);
    HAL_UART_Transmit(&huart1, end, 3, 10);
}

void TJC_Page(uint8_t pageId)
{
    sprintf(cmd_buf, "page %d", pageId);
    TJC_SendCommand(cmd_buf);
    HAL_Delay(20);
}

void TJC_SetText(const char *obj, const char *txt)
{
    sprintf(cmd_buf, "%s.txt=\"%s\"", obj, txt);
    TJC_SendCommand(cmd_buf);
}

void TJC_SetNumber(const char *obj, int32_t val)
{
    sprintf(cmd_buf, "%s.val=%ld", obj, (long)val);
    TJC_SendCommand(cmd_buf);
}

void TJC_SetVisibility(const char *obj, uint8_t visible)
{
    sprintf(cmd_buf, "vis %s,%d", obj, visible);
    TJC_SendCommand(cmd_buf);
}

void TJC_ClearScreen(void)
{
    TJC_SendCommand("cls BLACK");
    HAL_Delay(20);
}

void TJC_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    sprintf(cmd_buf, "fill %d,%d,%d,%d,%d", x, y, w, h, color);
    TJC_SendCommand(cmd_buf);
}

void TJC_DrawLine(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color)
{
    sprintf(cmd_buf, "line %d,%d,%d,%d,%d", x0, y0, x1, y1, color);
    TJC_SendCommand(cmd_buf);
}

void TJC_DrawStr(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *str,
                 uint16_t fontcolor, uint16_t bgcolor, uint8_t fontid,
                 uint8_t xcenter, uint8_t ycenter)
{
    sprintf(cmd_buf, "xstr %d,%d,%d,%d,%d,%d,%d,%d,%d,1,\"%s\"",
            x, y, w, h, fontid, fontcolor, bgcolor, xcenter, ycenter, str);
    TJC_SendCommand(cmd_buf);
}

void TJC_DoEvents(void)
{
    TJC_SendCommand("doevents");
}

void TJC_DrawNum(uint16_t x, uint16_t y, uint16_t w, uint16_t h, int32_t num,
                 uint16_t fontcolor, uint16_t bgcolor, uint8_t fontid, uint8_t len)
{
    sprintf(cmd_buf, "xstr %d,%d,%d,%d,%d,%d,%d,0,0,1,\"%0*ld\"",
            x, y, w, h, fontid, fontcolor, bgcolor, len, (long)num);
    TJC_SendCommand(cmd_buf);
}
