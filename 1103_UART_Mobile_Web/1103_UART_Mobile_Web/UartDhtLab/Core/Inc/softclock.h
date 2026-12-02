/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    softclock.h
  * @brief   TIM6 驱动的软件时钟（基础版不启用 RTC）
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __SOFTCLOCK_H
#define __SOFTCLOCK_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

typedef struct {
  uint8_t year;     /* 2000 + year */
  uint8_t month;    /* 1 - 12 */
  uint8_t day;      /* 1 - 31 */
  uint8_t week;     /* 1 - 7 = Monday - Sunday */
  uint8_t hour;     /* 0 - 23 */
  uint8_t minute;   /* 0 - 59 */
  uint8_t second;   /* 0 - 59 */
} SoftClock;

extern volatile SoftClock g_clock;
extern volatile uint8_t   g_clock_tick;      /* TIM6 每秒置 1，主循环清零 */
extern volatile uint8_t   g_clock_changed;   /* 校时/按键改时后置 1，触发重画 */

void SoftClock_Init(void);
void SoftClock_OnTimerIRQ(void);             /* 在 TIM6 中断里调用 */
void SoftClock_SetDateTime(const SoftClock *src);
void SoftClock_Adjust(uint8_t field, int8_t delta);
uint8_t SoftClock_DaysInMonth(uint8_t year, uint8_t month);
const char *SoftClock_WeekName(uint8_t week);

#define CLOCK_ADJ_HOUR    0U
#define CLOCK_ADJ_MINUTE  1U
#define CLOCK_ADJ_SECOND  2U

#ifdef __cplusplus
}
#endif

#endif /* __SOFTCLOCK_H */
