/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    board.h
  * @brief   实验6 板级资源映射：LCD / 数码管 / DHT11 / 按键 / 串口
  *
  *          本文件的全部宏都集中在“第11章 1101 USARTLCD”工程的同一套接线，
  *          若实际开发板与下列地址、引脚不同，只需改本文件，不动其它 .c。
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __BOARD_H
#define __BOARD_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

/* ------------------------------------------------------------------ */
/* FSMC 存储区                                                          */
/*   Bank1 NE3 : 数码管锁存（第11章 数码管）                              */
/*   Bank1 NE4 : ILI9341 LCD，RS 接 A6                                   */
/*   HADDR[25:1] 接 FSMC_A[24:0]，16 位总线时 A6 对应地址偏移 0x80        */
/* ------------------------------------------------------------------ */
#define SEG_BASE_ADDR       0x68000000UL        /* FSMC NE3 */
#define SEG_DATA_ADDR       (*(volatile uint16_t *)SEG_BASE_ADDR)
#define SEG_SEL_ADDR        (*(volatile uint16_t *)(SEG_BASE_ADDR + 0x02))

#define LCD_BASE_ADDR       0x6C000000UL        /* FSMC NE4 */
#define LCD_REG_ADDR        (*(volatile uint16_t *)LCD_BASE_ADDR)
#define LCD_RAM_ADDR        (*(volatile uint16_t *)(LCD_BASE_ADDR + 0x80))

/* ------------------------------------------------------------------ */
/* DHT11                                                               */
/* ------------------------------------------------------------------ */
#define DHT11_GPIO_PORT     GPIOC
#define DHT11_GPIO_PIN      GPIO_PIN_13
#define DHT11_EXTI_IRQn     EXTI15_10_IRQn

/* ------------------------------------------------------------------ */
/* 调时按键（上拉，按下为低）                                            */
/* ------------------------------------------------------------------ */
#define KEY_HOUR_PORT       GPIOE
#define KEY_HOUR_PIN        GPIO_PIN_0
#define KEY_MIN_PORT        GPIOE
#define KEY_MIN_PIN         GPIO_PIN_1
#define KEY_SEC_PORT        GPIOE
#define KEY_SEC_PIN         GPIO_PIN_2

/* ------------------------------------------------------------------ */
/* LCD 布局（320x240 横屏，左上角为原点）                                 */
/* ------------------------------------------------------------------ */
#define LCD_WIDTH           320
#define LCD_HEIGHT          240
#define LCD_SPLIT_Y         120         /* 上半白底 / 下半蓝底分界 */

#define TITLE_Y             24
#define TIME_X              80
#define TIME_Y              64
#define DATE_Y              100
#define TEMP_X              16
#define TEMP_Y              120
#define HUMI_X              16
#define HUMI_Y              144
#define STATUS_X            16
#define STATUS_Y            208

#ifdef __cplusplus
}
#endif

#endif /* __BOARD_H */
