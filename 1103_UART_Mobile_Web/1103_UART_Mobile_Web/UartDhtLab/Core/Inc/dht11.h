/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    dht11.h
  * @brief   DHT11 单总线驱动（PC13，EXTI 双边沿 + DWT 周期计数测脉宽）
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __DHT11_H
#define __DHT11_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

/* status 取值 */
#define DHT11_OK             0U   /* 本次读取成功 */
#define DHT11_ERR_TIMEOUT    1U   /* 没有收到足够脉冲 / 启动后无响应 */
#define DHT11_ERR_PULSE      2U   /* 脉宽超出合理范围 */
#define DHT11_ERR_CHECKSUM   3U   /* 40 位数据求和不符 */

typedef struct {
  volatile uint8_t  status;        /* 最近一次读取结果 */
  volatile uint8_t  valid;         /* 是否曾经成功过（1 = 有可用数据） */
  volatile uint8_t  humidity;      /* 湿度整数部分 %RH */
  volatile uint8_t  temperature;   /* 温度整数部分 ℃ */
  volatile uint8_t  temp_frac;     /* 温度小数部分（0.1 ℃） */
  volatile uint8_t  raw[5];        /* 最近一次成功读取的 5 字节 */
  volatile uint32_t successes;     /* 成功次数 */
  volatile uint32_t failures;      /* 失败次数 */
} DHT11_Data;

extern DHT11_Data dht11;

void DHT11_Init(void);
void DHT11_Task(void);
void DHT11_EXTI_Handler(void);

void DWT_DelayUs(uint32_t us);
void DWT_Init(void);

#ifdef __cplusplus
}
#endif

#endif /* __DHT11_H */
