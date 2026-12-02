/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    softclock.c
  * @brief   TIM6 1 Hz 软件时钟：开机时间取编译时刻，之后按秒进位（基础版无 RTC）
  ******************************************************************************
  */
/* USER CODE END Header */

#include "softclock.h"

volatile SoftClock g_clock;
volatile uint8_t   g_clock_tick = 0U;
volatile uint8_t   g_clock_changed = 0U;

static const char *const WEEK_NAMES[7] = {
  "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"
};

static const char *const MONTH_NAMES[12] = {
  "Jan", "Feb", "Mar", "Apr", "May", "Jun",
  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

/* ------------------------------------------------------------------ */
/* 开机时间：用编译器写入的 __DATE__ / __TIME__，烧录后就是“今天”的日期时间。   */
/* __DATE__ 形如 "Dec  1 2026"，__TIME__ 形如 "16:48:05"。                  */
/* 这样即使没有 RTC、没有上位机校时，复位后也不是一个固定的示例日期。          */
/* ------------------------------------------------------------------ */
static uint8_t BuildMonth(const char *s)
{
  uint8_t i;
  for (i = 0U; i < 12U; i++) {
    if (s[0] == MONTH_NAMES[i][0] && s[1] == MONTH_NAMES[i][1] && s[2] == MONTH_NAMES[i][2]) {
      return (uint8_t)(i + 1U);
    }
  }
  return 1U;
}

static uint8_t BuildDay(const char *s)
{
  uint8_t d = 0U;
  if (s[0] >= '0' && s[0] <= '9') {
    d = (uint8_t)(s[0] - '0');
  }
  if (s[1] >= '0' && s[1] <= '9') {
    d = (uint8_t)(d * 10U + (uint8_t)(s[1] - '0'));
  }
  return d;
}

static uint16_t DaysSince2000(uint16_t y, uint8_t m, uint8_t d)
{
  uint16_t days = 0U;
  uint16_t yy;
  uint8_t i;

  for (yy = 2000U; yy < y; yy++) {
    days = (uint16_t)(days + (SoftClock_DaysInMonth((uint8_t)(yy - 2000U), 2U) == 29U ? 366U : 365U));
  }
  for (i = 1U; i < m; i++) {
    days = (uint16_t)(days + SoftClock_DaysInMonth((uint8_t)(y - 2000U), i));
  }
  return (uint16_t)(days + d - 1U);
}

void SoftClock_Init(void)
{
  static const char build_date[] = __DATE__;
  static const char build_time[] = __TIME__;
  uint16_t year = (uint16_t)(build_date[7] - '0') * 1000U
                + (uint16_t)(build_date[8] - '0') * 100U
                + (uint16_t)(build_date[9] - '0') * 10U
                + (uint16_t)(build_date[10] - '0');
  uint8_t month = BuildMonth(build_date);
  uint8_t day = BuildDay(&build_date[4]);
  uint16_t days;

  if (year < 2000U || year > 2099U) {
    year = 2026U;                       /* 极端情况下的兜底 */
  }
  if (month < 1U || month > 12U) {
    month = 1U;
  }
  if (day < 1U || day > SoftClock_DaysInMonth((uint8_t)(year - 2000U), month)) {
    day = 1U;
  }

  days = DaysSince2000(year, month, day);

  g_clock.year = (uint8_t)(year - 2000U);
  g_clock.month = month;
  g_clock.day = day;
  g_clock.week = (uint8_t)(((days + 5U) % 7U) + 1U);   /* 2000-01-01 是周六 */
  g_clock.hour = (uint8_t)((build_time[0] - '0') * 10U + (uint8_t)(build_time[1] - '0'));
  g_clock.minute = (uint8_t)((build_time[3] - '0') * 10U + (uint8_t)(build_time[4] - '0'));
  g_clock.second = (uint8_t)((build_time[6] - '0') * 10U + (uint8_t)(build_time[7] - '0'));
  g_clock_tick = 0U;
  g_clock_changed = 1U;
}

uint8_t SoftClock_DaysInMonth(uint8_t year, uint8_t month)
{
  static const uint8_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  uint8_t y = (uint8_t)(2000U + year);

  if (month < 1U || month > 12U) {
    return 0U;
  }
  if (month != 2U) {
    return days[month - 1U];
  }
  if (((y % 4U) == 0U && (y % 100U) != 0U) || (y % 400U) == 0U) {
    return 29U;
  }
  return 28U;
}

const char *SoftClock_WeekName(uint8_t week)
{
  if (week < 1U || week > 7U) {
    return "?";
  }
  return WEEK_NAMES[week - 1U];
}

void SoftClock_OnTimerIRQ(void)
{
  g_clock.second++;
  if (g_clock.second >= 60U) {
    g_clock.second = 0U;
    g_clock.minute++;
    if (g_clock.minute >= 60U) {
      g_clock.minute = 0U;
      g_clock.hour++;
      if (g_clock.hour >= 24U) {
        g_clock.hour = 0U;      /* 基础版：午夜不改日期，见“功能边界” */
      }
    }
  }
  g_clock_tick = 1U;
}

/**
  * @brief  整组写入。调用者已在外部短暂屏蔽 TIM6 中断，避免七个字段写到一半。
  */
void SoftClock_SetDateTime(const SoftClock *src)
{
  g_clock.year = src->year;
  g_clock.month = src->month;
  g_clock.day = src->day;
  g_clock.week = src->week;
  g_clock.hour = src->hour;
  g_clock.minute = src->minute;
  g_clock.second = src->second;
  g_clock_changed = 1U;
}

/**
  * @brief  按键调时：只改动某个字段，并按 24/60 循环进位。
  */
void SoftClock_Adjust(uint8_t field, int8_t delta)
{
  int16_t v;

  switch (field) {
    case CLOCK_ADJ_HOUR:
      v = (int16_t)g_clock.hour + delta;
      if (v < 0) v += 24;
      if (v > 23) v -= 24;
      g_clock.hour = (uint8_t)v;
      break;
    case CLOCK_ADJ_MINUTE:
      v = (int16_t)g_clock.minute + delta;
      if (v < 0) v += 60;
      if (v > 59) v -= 60;
      g_clock.minute = (uint8_t)v;
      break;
    case CLOCK_ADJ_SECOND:
      v = (int16_t)g_clock.second + delta;
      if (v < 0) v += 60;
      if (v > 59) v -= 60;
      g_clock.second = (uint8_t)v;
      break;
    default:
      return;
  }
  g_clock_changed = 1U;
}
