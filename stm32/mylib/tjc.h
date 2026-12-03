#ifndef __TJC_H
#define __TJC_H

#include "stm32f1xx_hal.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

void TJC_Init(void);
void TJC_SendCommand(const char *cmd);
void TJC_Page(uint8_t pageId);
void TJC_SetText(const char *obj, const char *txt);
void TJC_SetNumber(const char *obj, int32_t val);
void TJC_SetVisibility(const char *obj, uint8_t visible);
void TJC_ClearScreen(void);
void TJC_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void TJC_DrawLine(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color);
void TJC_DrawStr(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const char *str,
                 uint16_t fontcolor, uint16_t bgcolor, uint8_t fontid,
                 uint8_t xcenter, uint8_t ycenter);
void TJC_DoEvents(void);
void TJC_DrawNum(uint16_t x, uint16_t y, uint16_t w, uint16_t h, int32_t num,
                 uint16_t fontcolor, uint16_t bgcolor, uint8_t fontid, uint8_t len);

#endif
