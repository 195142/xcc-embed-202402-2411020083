/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    lcd.c
  * @brief   ILI9341 320x240 横屏驱动（FSMC 16 位并口，NE4 + A6 作为 RS）
  *
  *  数据通路：CPU 写 0x6C000000 -> 命令；写 0x6C000080 -> 数据。
  *  FSMC 时序在 MX_FSMC_Init() 中配置（ADDSET=2, DATAST=12）。
  ******************************************************************************
  */
/* USER CODE END Header */

#include "lcd.h"
#include "lcdfont.h"

/* ---------------- 底层读写 ---------------- */
static void LCD_WR_REG(uint16_t reg)
{
  LCD_REG_ADDR = reg;
}

static void LCD_WR_DATA(uint16_t data)
{
  LCD_RAM_ADDR = data;
}

static uint16_t LCD_RD_DATA(void)
{
  return LCD_RAM_ADDR;
}

/* ---------------- 窗口与清屏 ---------------- */
void LCD_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);

void LCD_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
  LCD_WR_REG(0x2A);
  LCD_WR_DATA(x0 >> 8);
  LCD_WR_DATA(x0 & 0xFF);
  LCD_WR_DATA(x1 >> 8);
  LCD_WR_DATA(x1 & 0xFF);

  LCD_WR_REG(0x2B);
  LCD_WR_DATA(y0 >> 8);
  LCD_WR_DATA(y0 & 0xFF);
  LCD_WR_DATA(y1 >> 8);
  LCD_WR_DATA(y1 & 0xFF);

  LCD_WR_REG(0x2C);
}

static void LCD_FillFast(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color)
{
  uint32_t n;
  LCD_SetWindow(x0, y0, x1, y1);
  n = (uint32_t)(x1 - x0 + 1) * (uint32_t)(y1 - y0 + 1);
  while (n--) {
    LCD_WR_DATA(color);
  }
}

void LCD_Clear(uint16_t color)
{
  LCD_FillFast(0, 0, LCD_WIDTH - 1, LCD_HEIGHT - 1, color);
}

/**
  * @brief  填充矩形，x1/y1 为“包含”的最后一个像素（与手册中坐标语义一致）。
  */
void LCD_Fill(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color)
{
  if (x0 >= LCD_WIDTH) x0 = LCD_WIDTH - 1;
  if (y0 >= LCD_HEIGHT) y0 = LCD_HEIGHT - 1;
  if (x1 >= LCD_WIDTH) x1 = LCD_WIDTH - 1;
  if (y1 >= LCD_HEIGHT) y1 = LCD_HEIGHT - 1;
  if (x0 > x1 || y0 > y1) return;
  LCD_FillFast(x0, y0, x1, y1, color);
}

void LCD_DrawPoint(uint16_t x, uint16_t y, uint16_t color)
{
  if (x >= LCD_WIDTH || y >= LCD_HEIGHT) return;
  LCD_SetWindow(x, y, x, y);
  LCD_WR_DATA(color);
}

/* ---------------- 初始化 ---------------- */
/**
  * @brief  ILI9341 上电初始化。FSMC 必须已由 MX_FSMC_Init() 配置完成。
  */
void LCD_Init(void)
{
  HAL_Delay(50);                /* 等待 LCD 电源与复位稳定 */

  LCD_WR_REG(0x01);             /* software reset */
  HAL_Delay(120);

  LCD_WR_REG(0xCF);
  LCD_WR_DATA(0x00); LCD_WR_DATA(0xC1); LCD_WR_DATA(0x30);

  LCD_WR_REG(0xED);
  LCD_WR_DATA(0x64); LCD_WR_DATA(0x03); LCD_WR_DATA(0x12); LCD_WR_DATA(0x81);

  LCD_WR_REG(0xE8);
  LCD_WR_DATA(0x85); LCD_WR_DATA(0x00); LCD_WR_DATA(0x78);

  LCD_WR_REG(0xCB);
  LCD_WR_DATA(0x39); LCD_WR_DATA(0x2C); LCD_WR_DATA(0x00);
  LCD_WR_DATA(0x34); LCD_WR_DATA(0x02);

  LCD_WR_REG(0xF7);
  LCD_WR_DATA(0x20);

  LCD_WR_REG(0xEA);
  LCD_WR_DATA(0x00); LCD_WR_DATA(0x00);

  LCD_WR_REG(0xC0);             /* Power control 1 */
  LCD_WR_DATA(0x23);

  LCD_WR_REG(0xC1);             /* Power control 2 */
  LCD_WR_DATA(0x10);

  LCD_WR_REG(0xC5);             /* VCOM control */
  LCD_WR_DATA(0x3E); LCD_WR_DATA(0x28);

  LCD_WR_REG(0xC7);             /* VCOM offset */
  LCD_WR_DATA(0x86);

  LCD_WR_REG(0x36);             /* Memory Access Control: MV + BGR = 横屏 320x240 */
  LCD_WR_DATA(0x28);

  LCD_WR_REG(0x3A);             /* Pixel Format: RGB565 */
  LCD_WR_DATA(0x55);

  LCD_WR_REG(0xB1);             /* Frame rate */
  LCD_WR_DATA(0x00); LCD_WR_DATA(0x18);

  LCD_WR_REG(0xB6);             /* Display function control */
  LCD_WR_DATA(0x08); LCD_WR_DATA(0x82); LCD_WR_DATA(0x27);

  LCD_WR_REG(0xF2);             /* 3Gamma disable */
  LCD_WR_DATA(0x00);

  LCD_WR_REG(0x26);             /* Gamma curve 1 */
  LCD_WR_DATA(0x01);

  LCD_WR_REG(0xE0);             /* Positive gamma */
  LCD_WR_DATA(0x0F); LCD_WR_DATA(0x31); LCD_WR_DATA(0x2B); LCD_WR_DATA(0x0C);
  LCD_WR_DATA(0x0E); LCD_WR_DATA(0x08); LCD_WR_DATA(0x4E); LCD_WR_DATA(0xF1);
  LCD_WR_DATA(0x37); LCD_WR_DATA(0x07); LCD_WR_DATA(0x10); LCD_WR_DATA(0x03);
  LCD_WR_DATA(0x0E); LCD_WR_DATA(0x09); LCD_WR_DATA(0x00);

  LCD_WR_REG(0xE1);             /* Negative gamma */
  LCD_WR_DATA(0x00); LCD_WR_DATA(0x0E); LCD_WR_DATA(0x14); LCD_WR_DATA(0x03);
  LCD_WR_DATA(0x11); LCD_WR_DATA(0x07); LCD_WR_DATA(0x31); LCD_WR_DATA(0xC1);
  LCD_WR_DATA(0x28); LCD_WR_DATA(0x08); LCD_WR_DATA(0x0F); LCD_WR_DATA(0x0C);
  LCD_WR_DATA(0x31); LCD_WR_DATA(0x36); LCD_WR_DATA(0x0F);

  LCD_WR_REG(0x11);             /* Sleep out */
  HAL_Delay(120);

  LCD_WR_REG(0x29);             /* Display on */
  HAL_Delay(20);

  LCD_Clear(LCD_WHITE);
}

/**
  * @brief  读取 0xD3 设备 ID（仅用于诊断；读时序不满足时返回 0xFFFF）。
  */
uint16_t LCD_ReadID(void)
{
  uint16_t id;
  LCD_WR_REG(0xD3);
  (void)LCD_RD_DATA();          /* dummy read */
  (void)LCD_RD_DATA();
  id = (uint16_t)(LCD_RD_DATA() & 0x00FF) << 8;
  id |= (uint16_t)(LCD_RD_DATA() & 0x00FF);
  return id;
}

/* ---------------- 字符绘制 ---------------- */
uint16_t LCD_FontWidth(uint8_t size)
{
  switch (size) {
    case LCD_FONT_32: return 16;
    case LCD_FONT_24: return 12;
    default:          return 8;
  }
}

static const unsigned char *LCD_Glyph(char ch, uint8_t size, uint8_t *w, uint8_t *h, uint8_t *stride)
{
  const uint8_t *base;
  uint8_t index;

  if (ch < 0x20 || ch > 0x7E) ch = '?';
  index = (uint8_t)(ch - 0x20);

  switch (size) {
    case LCD_FONT_32:
      *w = 16; *h = 32; *stride = 2;
      base = &asc2_1632[index][0];
      break;
    case LCD_FONT_24:
      *w = 12; *h = 24; *stride = 2;
      base = &asc2_1224[index][0];
      break;
    default:
      *w = 8; *h = 16; *stride = 1;
      base = &asc2_1608[index][0];
      break;
  }
  return base;
}

/**
  * @brief  在 (x,y) 画一个字符。
  * @param  overlay 1 = 只画前景（背景不重画）；0 = 连同背景一起填。
  */
void LCD_ShowChar(uint16_t x, uint16_t y, char ch, uint8_t size,
                  uint16_t color, uint16_t bg, uint8_t overlay)
{
  uint8_t w, h, stride, row, b, k;
  const unsigned char *p = LCD_Glyph(ch, size, &w, &h, &stride);

  if (!overlay) {
    /* 整格重画：一次开窗后连续写点，比逐点开窗快一个数量级 */
    LCD_SetWindow(x, y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1));
    for (row = 0; row < h; row++) {
      for (k = 0; k < w; k++) {
        uint8_t data = p[row * stride + (k >> 3)];
        LCD_WR_DATA((data & (0x80 >> (k & 7))) ? color : bg);
      }
    }
    return;
  }

  for (row = 0; row < h; row++) {
    for (b = 0; b < stride; b++) {
      uint8_t data = p[row * stride + b];
      for (k = 0; k < 8; k++) {
        uint16_t px = (uint16_t)(x + b * 8 + k);
        if ((b * 8 + k) >= w) break;
        if (data & (0x80 >> k)) {
          LCD_DrawPoint(px, (uint16_t)(y + row), color);
        } else if (!overlay) {
          LCD_DrawPoint(px, (uint16_t)(y + row), bg);
        }
      }
    }
  }
}

void LCD_ShowString(uint16_t x, uint16_t y, const char *str, uint8_t size,
                    uint16_t color, uint16_t bg, uint8_t overlay)
{
  uint16_t cw = LCD_FontWidth(size);
  while (*str) {
    LCD_ShowChar(x, y, *str++, size, color, bg, overlay);
    x = (uint16_t)(x + cw);
    if (x + cw > LCD_WIDTH) break;
  }
}

void LCD_ShowNum(uint16_t x, uint16_t y, uint32_t num, uint8_t len, uint8_t size,
                 uint16_t color, uint16_t bg, uint8_t overlay)
{
  uint16_t cw = LCD_FontWidth(size);
  uint8_t i;
  for (i = 0; i < len; i++) {
    uint32_t div = 1;
    uint8_t d, n = (uint8_t)(len - 1 - i);
    while (n--) div *= 10;
    d = (uint8_t)((num / div) % 10);
    LCD_ShowChar((uint16_t)(x + i * cw), y, (char)('0' + d), size, color, bg, overlay);
  }
}
