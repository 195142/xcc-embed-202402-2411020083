/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    lcd.h
  * @brief   ILI9341 320x240 横屏驱动（FSMC 16 位并口，NE4 + A6 作为 RS）
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __LCD_H
#define __LCD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "board.h"

/* 常用颜色 RGB565 */
#define LCD_WHITE           0xFFFF
#define LCD_BLACK           0x0000
#define LCD_BLUE            0x001F
#define LCD_RED             0xF800
#define LCD_GREEN           0x07E0
#define LCD_YELLOW          0xFFE0
#define LCD_GRAY            0x8430
#define LCD_DARKBLUE        0x01CF
#define LCD_LIGHTBLUE       0x7D7C
#define LCD_ORANGE          0xFD20

/* 字体大小：16 -> 8x16，24 -> 12x24，32 -> 16x32 */
#define LCD_FONT_16         16
#define LCD_FONT_24         24
#define LCD_FONT_32         32

void LCD_Init(void);
uint16_t LCD_ReadID(void);

void LCD_Clear(uint16_t color);
void LCD_Fill(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color);
void LCD_DrawPoint(uint16_t x, uint16_t y, uint16_t color);

void LCD_ShowChar(uint16_t x, uint16_t y, char ch, uint8_t size,
                  uint16_t color, uint16_t bg, uint8_t overlay);
void LCD_ShowString(uint16_t x, uint16_t y, const char *str, uint8_t size,
                    uint16_t color, uint16_t bg, uint8_t overlay);
void LCD_ShowNum(uint16_t x, uint16_t y, uint32_t num, uint8_t len, uint8_t size,
                 uint16_t color, uint16_t bg, uint8_t overlay);

uint16_t LCD_FontWidth(uint8_t size);

#ifdef __cplusplus
}
#endif

#endif /* __LCD_H */
