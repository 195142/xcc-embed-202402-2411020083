/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    seg7.h
  * @brief   8 位数码管动态扫描（TIM7 1 kHz，每个节拍点亮一位）
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __SEG7_H
#define __SEG7_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

#define SEG7_DIGITS   8U

void SEG7_Init(void);

/* 底层：写段码 / 写位选（由扫描节拍调用） */
void SEG7_WriteSegments(uint8_t pattern);
void SEG7_WriteSelect(uint8_t mask);

/* 供主循环使用：直接给出 6 位显示内容（时 分 秒） */
void SEG7_SetTime(uint8_t hour, uint8_t minute, uint8_t second);

/* 一位空显示，用于自检 */
void SEG7_SetRaw(const uint8_t *patterns, uint8_t count);

/* 在 TIM7 中断里调用：每次前进一步，点亮下一位 */
void SEG7_ScanTick(void);

#ifdef __cplusplus
}
#endif

#endif /* __SEG7_H */
