/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    app_uart.c
  * @brief   实验7 串口业务层实现
  *
  *  分工：
  *    中断回调 -> 只负责“收一个字节、进队列、重开中断”，绝不做解析；
  *    主循环   -> 每轮最多取 1 字节：空闲态等 0xFF 探测，进入 300 ms 时间窗后
  *                收集七字节日期时间，整帧校验通过才写时钟，然后回 ACK；
  *    上行     -> 每次 DHT11 有效采集发一帧 ENV，每次失败发一帧 ERR，
  *                不再用“每收一字节回一个二进制计数”的旧做法。
  ******************************************************************************
  */
/* USER CODE END Header */

#include "app_uart.h"
#include "protocol.h"
#include "softclock.h"
#include "board.h"

extern UART_HandleTypeDef huart1;

#define TX_TIMEOUT_MS   30U     /* 十几字节 @115200 约 1.3 ms，30 ms 足够 */

volatile UartStats g_uart_stats;

static volatile uint8_t s_queue[APP_UART_QUEUE_SIZE];
static volatile uint8_t s_head;      /* 写指针（中断） */
static volatile uint8_t s_tail;      /* 读指针（主循环） */
static volatile uint8_t s_count;     /* 已存字节数，最大 APP_UART_QUEUE_SIZE-1 */

static uint8_t  s_rx_byte;           /* HAL 单字节接收缓冲 */
static uint8_t  s_time[PROTO_TIME_LEN];
static uint8_t  s_time_len;
static uint8_t  s_rx_state;          /* 0 = 等探测，1 = 收七字节 */
static uint32_t s_window_tick;
static uint16_t s_ack_seq;
static uint8_t  s_last_result = PROTO_ACK_OK;

void AppUART_Init(void)
{
  s_head = 0U;
  s_tail = 0U;
  s_count = 0U;
  s_time_len = 0U;
  s_rx_state = 0U;
  s_window_tick = HAL_GetTick();
  s_ack_seq = 0U;
  s_last_result = PROTO_ACK_OK;

  g_uart_stats.bytes = 0U;
  g_uart_stats.probes = 0U;
  g_uart_stats.frames = 0U;
  g_uart_stats.sync_ok = 0U;
  g_uart_stats.sync_bad = 0U;
  g_uart_stats.timeouts = 0U;
  g_uart_stats.ignored = 0U;
  g_uart_stats.overflows = 0U;
  g_uart_stats.acks = 0U;
  g_uart_stats.tx_frames = 0U;

  (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
}

uint8_t AppUART_LastAckResult(void)
{
  return s_last_result;
}

uint16_t AppUART_LastAckSeq(void)
{
  return s_ack_seq;
}

/**
  * @brief  串口接收完成回调：只入队 + 重开中断，代价固定、不阻塞。
  */
void AppUART_RxISR(uint8_t byte)
{
  uint8_t next = (uint8_t)((s_head + 1U) % APP_UART_QUEUE_SIZE);

  if (next != s_tail) {
    s_queue[s_head] = byte;
    s_head = next;
    s_count++;
  } else {
    g_uart_stats.overflows++;          /* 队满丢字节，不覆盖未处理数据 */
  }
}

/* ------------------------------------------------------------------ */
/* 上行发送                                                            */
/* ------------------------------------------------------------------ */
static void AppUART_Write(const uint8_t *buf, uint8_t len)
{
  (void)HAL_UART_Transmit(&huart1, (uint8_t *)buf, (uint16_t)len, TX_TIMEOUT_MS);
}

void AppUART_SendEnv(uint8_t temp_i, uint8_t temp_f, uint8_t humi_i, uint8_t humi_f, uint32_t seq)
{
  uint8_t buf[PROTO_MAX_FRAME];
  uint8_t len = Proto_BuildEnv(buf, temp_i, temp_f, humi_i, humi_f, seq);

  AppUART_Write(buf, len);
  g_uart_stats.tx_frames++;
}

void AppUART_SendErr(uint8_t code, uint32_t seq)
{
  uint8_t buf[PROTO_MAX_FRAME];
  uint8_t len = Proto_BuildErr(buf, code, seq);

  AppUART_Write(buf, len);
  g_uart_stats.tx_frames++;
}

static void AppUART_SendAck(uint8_t result)
{
  uint8_t    buf[PROTO_MAX_FRAME];
  SoftClock  now;
  uint8_t    len;

  s_ack_seq++;
  s_last_result = result;

  now.year   = g_clock.year;
  now.month  = g_clock.month;
  now.day    = g_clock.day;
  now.week   = g_clock.week;
  now.hour   = g_clock.hour;
  now.minute = g_clock.minute;
  now.second = g_clock.second;

  len = Proto_BuildAck(buf, result, s_ack_seq, &now);
  AppUART_Write(buf, len);
  g_uart_stats.acks++;
}

/* ------------------------------------------------------------------ */
/* 下行解析                                                            */
/* ------------------------------------------------------------------ */
static void AppUART_Commit(const uint8_t *f)
{
  SoftClock t;

  t.year   = (uint8_t)(f[0] % 100U);
  t.month  = f[1];
  t.day    = f[2];
  t.week   = Proto_Weekday(f[0], f[1], f[2]);
  t.hour   = f[3];
  t.minute = f[4];
  t.second = f[5];

  __disable_irq();                     /* 七个字段一次写完，期间 TIM6 不进位 */
  SoftClock_SetDateTime(&t);
  __enable_irq();
}

/**
  * @brief  主循环任务：每轮最多处理 1 个字节，保证 LCD/DHT 不被串口饿死。
  */
void AppUART_Task(void)
{
  uint8_t b;
  uint8_t rc;

  /* 时间窗内一个字节都没来：超时回空闲态，并回一帧 ACK(TIMEOUT) 告知电脑 */
  if ((s_rx_state != 0U) && (s_count == 0U) &&
      ((uint32_t)(HAL_GetTick() - s_window_tick) > PROTO_TIME_WINDOW_MS)) {
    s_rx_state = 0U;
    s_time_len = 0U;
    g_uart_stats.timeouts++;
    AppUART_SendAck(PROTO_ACK_TIMEOUT);
    return;
  }

  if (s_count == 0U) {
    return;
  }

  b = s_queue[s_tail];
  s_tail = (uint8_t)((s_tail + 1U) % APP_UART_QUEUE_SIZE);
  s_count--;
  g_uart_stats.bytes++;

  if (s_rx_state == 0U) {
    if (b == PROTO_PROBE) {
      /* 帧边界：回 ACK(INVALID)，告诉电脑“我这边已经对齐，可以发七字节了” */
      g_uart_stats.probes++;
      s_time_len = 0U;
      s_window_tick = HAL_GetTick();
      s_rx_state = 1U;
      AppUART_SendAck(PROTO_ACK_INVALID);
    } else {
      g_uart_stats.ignored++;
    }
    return;
  }

  /* 重复探测：把窗口重新计时，不吞进数据帧 */
  if ((b == PROTO_PROBE) && (s_time_len == 0U)) {
    g_uart_stats.probes++;
    s_window_tick = HAL_GetTick();
    AppUART_SendAck(PROTO_ACK_INVALID);
    return;
  }

  s_time[s_time_len] = b;
  s_time_len++;
  s_window_tick = HAL_GetTick();

  if (s_time_len < PROTO_TIME_LEN) {
    return;
  }

  s_rx_state = 0U;
  s_time_len = 0U;
  g_uart_stats.frames++;

  rc = Proto_CheckTimeFrame(s_time);
  if (rc == 0U) {
    AppUART_Commit(s_time);
    g_uart_stats.sync_ok++;
    AppUART_SendAck(PROTO_ACK_OK);
  } else {
    g_uart_stats.sync_bad++;
    AppUART_SendAck((rc == 1U) ? PROTO_ACK_CHECKSUM : PROTO_ACK_INVALID);
  }
}

/**
  * @brief  HAL 接收完成回调。
  */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1) {
    AppUART_RxISR(s_rx_byte);
    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
  }
}

/**
  * @brief  串口错误回调：清错误标志并重新开启接收，避免一次噪声让串口永久停摆。
  */
void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1) {
    __HAL_UART_CLEAR_OREFLAG(huart);
    huart->ErrorCode = HAL_UART_ERROR_NONE;
    (void)HAL_UART_Receive_IT(&huart1, &s_rx_byte, 1U);
  }
}
