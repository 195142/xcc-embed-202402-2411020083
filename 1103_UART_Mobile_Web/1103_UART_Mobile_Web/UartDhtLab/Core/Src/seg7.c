/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    seg7.c
  * @brief   8 位数码管动态扫描，TIM7 每 1 ms 推进一位（刷新率 125 Hz）
  *
  *          段码位定义：bit0=a bit1=b bit2=c bit3=d bit4=e bit5=f bit6=g bit7=dp
  *          位选位定义：bit(n)=1 表示第 n 位导通（高有效）
  ******************************************************************************
  */
/* USER CODE END Header */

#include "seg7.h"
#include "board.h"

/* 0-9 的共阴段码 */
static const uint8_t SEG_CODE[10] = {
  0x3FU, 0x06U, 0x5BU, 0x4FU, 0x66U, 0x6DU, 0x7DU, 0x07U, 0x7FU, 0x6FU
};

static volatile uint8_t s_pattern[SEG7_DIGITS];   /* 每位要显示的段码 */
static volatile uint8_t s_index;                  /* 当前扫描到第几位 */

void SEG7_Init(void)
{
  uint8_t i;

  for (i = 0U; i < SEG7_DIGITS; i++) {
    s_pattern[i] = 0x00U;
  }
  s_index = 0U;

  SEG7_WriteSegments(0x00U);
  SEG7_WriteSelect(0x00U);
}

void SEG7_WriteSegments(uint8_t pattern)
{
  SEG_DATA_ADDR = pattern;
}

void SEG7_WriteSelect(uint8_t mask)
{
  SEG_SEL_ADDR = mask;
}

void SEG7_SetTime(uint8_t hour, uint8_t minute, uint8_t second)
{
  s_pattern[0] = SEG_CODE[(hour / 10U) % 10U];
  s_pattern[1] = SEG_CODE[hour % 10U];
  s_pattern[2] = (uint8_t)(SEG_CODE[(minute / 10U) % 10U] | 0x80U);   /* 分前小数点作为分隔 */
  s_pattern[3] = SEG_CODE[minute % 10U];
  s_pattern[4] = (uint8_t)(SEG_CODE[(second / 10U) % 10U] | 0x80U);
  s_pattern[5] = SEG_CODE[second % 10U];
  s_pattern[6] = 0x00U;
  s_pattern[7] = 0x00U;
}

void SEG7_SetRaw(const uint8_t *patterns, uint8_t count)
{
  uint8_t i;

  for (i = 0U; i < SEG7_DIGITS; i++) {
    s_pattern[i] = (i < count) ? patterns[i] : 0x00U;
  }
}

/**
  * @brief  TIM7 中断（1 kHz）里的一个扫描节拍：
  *         消隐 -> 送段码 -> 选通一位。6 位数码管 6 ms 走完一圈。
  */
void SEG7_ScanTick(void)
{
  uint8_t idx = s_index;

  SEG7_WriteSelect(0x00U);                    /* 先消隐，避免鬼影 */
  SEG7_WriteSegments(s_pattern[idx]);
  SEG7_WriteSelect((uint8_t)(1U << idx));

  idx++;
  if (idx >= SEG7_DIGITS) {
    idx = 0U;
  }
  s_index = idx;
}
