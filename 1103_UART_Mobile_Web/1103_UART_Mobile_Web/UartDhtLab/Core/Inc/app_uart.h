/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    app_uart.h
  * @brief   实验7 USART1 业务层：上行 ENV/ERR/TIME-ACK，下行 0xFF 探测 + 七字节校时
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __APP_UART_H
#define __APP_UART_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"

#define APP_UART_QUEUE_SIZE   128U    /* 环形队列容量，留一个空位 */

typedef struct {
  uint32_t bytes;        /* 收到的字节总数 */
  uint32_t probes;       /* 0xFF 探测帧数 */
  uint32_t frames;       /* 七字节校时帧数（含非法帧） */
  uint32_t sync_ok;      /* 校时成功次数 */
  uint32_t sync_bad;     /* 校时被拒绝次数（校验/日期） */
  uint32_t timeouts;     /* 探测后 300 ms 内没收满七字节 */
  uint32_t ignored;      /* 空闲态被忽略的字节 */
  uint32_t overflows;    /* 队列满丢弃字节 */
  uint32_t acks;         /* 发出的 ACK 帧数 */
  uint32_t tx_frames;    /* 发出的 ENV/ERR 上行帧数 */
} UartStats;

extern volatile UartStats g_uart_stats;

void AppUART_Init(void);
void AppUART_Task(void);

/* 上行：一次有效采集 / 一次采集失败 */
void AppUART_SendEnv(uint8_t temp_i, uint8_t temp_f, uint8_t humi_i, uint8_t humi_f, uint32_t seq);
void AppUART_SendErr(uint8_t code, uint32_t seq);

/* 最近一次校时结果与应答序号，供 LCD 显示 */
uint8_t  AppUART_LastAckResult(void);
uint16_t AppUART_LastAckSeq(void);

/* 由 HAL_UART_RxCpltCallback 调用，把刚收到的字节放入队列并重新开中断 */
void AppUART_RxISR(uint8_t byte);

#ifdef __cplusplus
}
#endif

#endif /* __APP_UART_H */
