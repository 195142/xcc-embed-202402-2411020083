/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    dht11.c
  * @brief   DHT11 单总线驱动（PC13，EXTI 双边沿 + DWT 周期计数测脉宽）
  *
  *  时序：主机拉低 >=18ms -> 释放 -> 传感器 80us 低 + 80us 高应答
  *        -> 40 位数据，每位 = 50us 低 + (26~28us 高 = 0 / 70us 高 = 1)
  *        -> 结束再间隔 >=2s 才能下一次读取
  *  本驱动不使用阻塞延时采集，脉宽由中断记录，主循环只做状态推进与解析。
  ******************************************************************************
  */
/* USER CODE END Header */

#include "dht11.h"
#include "board.h"
#include "main.h"

DHT11_Data dht11;

#define DHT_PULSES      41U          /* 1 个应答高电平 + 40 个数据位高电平 */
#define DHT_LOW_MS      21U          /* 主机拉低时间，数据手册要求 >=18ms */
#define DHT_WAIT_MS     12U          /* 启动后等待整包的最长时间 */
#define DHT_PERIOD_MS   2100U        /* 两次读取之间的最小间隔 */

#define CYC_PER_US      (SystemCoreClock / 1000000U)

typedef enum {
  DHT_STATE_IDLE = 0,
  DHT_STATE_LOW,
  DHT_STATE_WAIT
} DHT_State;

static volatile uint8_t   s_armed;
static volatile uint8_t   s_seen_rise;
static volatile uint32_t  s_rise_cyc;
static volatile uint8_t   s_pulse_idx;
static volatile uint16_t  s_pulses[DHT_PULSES];
static uint32_t           s_last_end;

/* ------------------------------------------------------------------ */
void DWT_Init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0U;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void DWT_DelayUs(uint32_t us)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t ticks = us * CYC_PER_US;
  while ((uint32_t)(DWT->CYCCNT - start) < ticks) {
  }
}

/* ------------------------------------------------------------------ */
static void DHT_PinInit(uint32_t mode, uint32_t pull)
{
  GPIO_InitTypeDef gpio = {0};

  if (mode == GPIO_MODE_OUTPUT_PP) {
    HAL_GPIO_WritePin(DHT11_GPIO_PORT, DHT11_GPIO_PIN, GPIO_PIN_RESET);
  }

  gpio.Pin = DHT11_GPIO_PIN;
  gpio.Mode = mode;
  gpio.Pull = pull;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(DHT11_GPIO_PORT, &gpio);
}

void DHT11_Init(void)
{
  DHT_PinInit(GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
  HAL_GPIO_WritePin(DHT11_GPIO_PORT, DHT11_GPIO_PIN, GPIO_PIN_SET);

  s_armed = 0U;
  s_seen_rise = 0U;
  s_pulse_idx = 0U;
  s_last_end = HAL_GetTick() - DHT_PERIOD_MS;   /* 上电即可进入第一次读取 */

  dht11.status = DHT11_ERR_TIMEOUT;
  dht11.valid = 0U;
  dht11.humidity = 0U;
  dht11.temperature = 0U;
  dht11.temp_frac = 0U;
  dht11.successes = 0U;
  dht11.failures = 0U;
}

/* ------------------------------------------------------------------ */
static void DHT_Finish(uint8_t status)
{
  s_armed = 0U;
  DHT_PinInit(GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
  HAL_GPIO_WritePin(DHT11_GPIO_PORT, DHT11_GPIO_PIN, GPIO_PIN_SET);

  dht11.status = status;
  if (status != DHT11_OK) {
    dht11.failures++;
  }
  s_last_end = HAL_GetTick();
}

/**
  * @brief  解析 41 个高电平脉宽。前 1 个是应答，后 40 个是数据位。
  */
static void DHT_Parse(void)
{
  uint8_t i, bits, bytes[5] = {0};
  uint16_t v;

  v = s_pulses[0];
  if (v < 30U || v > 200U) {
    DHT_Finish(DHT11_ERR_PULSE);
    return;
  }

  for (i = 0U; i < 40U; i++) {
    v = s_pulses[i + 1U];
    if (v < 5U || v > 150U) {
      DHT_Finish(DHT11_ERR_PULSE);
      return;
    }
    bits = (uint8_t)(i >> 3);
    bytes[bits] <<= 1;
    if (v >= 45U) {
      bytes[bits] |= 0x01U;
    }
  }

  if ((uint8_t)(bytes[0] + bytes[1] + bytes[2] + bytes[3]) != bytes[4]) {
    DHT_Finish(DHT11_ERR_CHECKSUM);
    return;
  }

  dht11.raw[0] = bytes[0];
  dht11.raw[1] = bytes[1];
  dht11.raw[2] = bytes[2];
  dht11.raw[3] = bytes[3];
  dht11.raw[4] = bytes[4];
  dht11.humidity = bytes[0];
  dht11.temperature = bytes[2];
  dht11.temp_frac = (uint8_t)(bytes[3] & 0x0FU);
  dht11.valid = 1U;
  dht11.successes++;

  DHT_Finish(DHT11_OK);
}

/**
  * @brief  主循环调用：推进“等待间隔 -> 拉低 -> 采集 -> 解析”的状态机。
  */
static uint8_t DHT_WaitLevel(GPIO_PinState level, uint32_t timeout_us, uint32_t *stamp)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t limit = timeout_us * CYC_PER_US;

  while (HAL_GPIO_ReadPin(DHT11_GPIO_PORT, DHT11_GPIO_PIN) != level) {
    if ((uint32_t)(DWT->CYCCNT - start) > limit) {
      return 0U;
    }
  }
  if (stamp != 0) {
    *stamp = DWT->CYCCNT;
  }
  return 1U;
}

/**
  * @brief  阻塞式完整读取一次（约 25 ms）。用轮询而不是中断测高电平宽度，
  *         避免 EXTI 在长中断/调试停核时把两个边沿合并成 0 us。
  */
static uint8_t DHT_ReadBlocking(void)
{
  uint32_t rise = 0U, fall = 0U;
  uint8_t i;

  DHT_PinInit(GPIO_MODE_OUTPUT_PP, GPIO_NOPULL);
  HAL_GPIO_WritePin(DHT11_GPIO_PORT, DHT11_GPIO_PIN, GPIO_PIN_RESET);
  HAL_Delay(DHT_LOW_MS);
  DHT_PinInit(GPIO_MODE_INPUT, GPIO_PULLUP);

  if (DHT_WaitLevel(GPIO_PIN_SET, 300U, &rise) == 0U) {        /* 应答高起点 */
    return DHT11_ERR_TIMEOUT;
  }
  if (DHT_WaitLevel(GPIO_PIN_RESET, 300U, &fall) == 0U) {      /* 应答高终点 */
    return DHT11_ERR_TIMEOUT;
  }
  s_pulses[0] = (uint16_t)((fall - rise) / CYC_PER_US);

  for (i = 0U; i < 40U; i++) {
    if (DHT_WaitLevel(GPIO_PIN_SET, 300U, &rise) == 0U) {      /* 数据位高起点 */
      return DHT11_ERR_TIMEOUT;
    }
    if (DHT_WaitLevel(GPIO_PIN_RESET, 300U, &fall) == 0U) {    /* 数据位高终点 */
      return DHT11_ERR_TIMEOUT;
    }
    s_pulses[i + 1U] = (uint16_t)((fall - rise) / CYC_PER_US);
  }
  s_pulse_idx = DHT_PULSES;
  return DHT11_OK;
}

void DHT11_Task(void)
{
  uint8_t st;

  if ((uint32_t)(HAL_GetTick() - s_last_end) < DHT_PERIOD_MS) {
    return;
  }

  st = DHT_ReadBlocking();
  if (st == DHT11_OK) {
    DHT_Parse();
  } else {
    DHT_Finish(st);
  }
}

/**
  * @brief  由 HAL_GPIO_EXTI_Callback 调用，记录一次高电平宽度。
  */
void DHT11_EXTI_Handler(void)
{
  uint32_t now;

  if (!s_armed) {
    return;
  }

  now = DWT->CYCCNT;
  if (HAL_GPIO_ReadPin(DHT11_GPIO_PORT, DHT11_GPIO_PIN) == GPIO_PIN_SET) {
    s_rise_cyc = now;
    s_seen_rise = 1U;
  } else if (s_seen_rise) {
    uint32_t us = (uint32_t)(now - s_rise_cyc) / CYC_PER_US;
    if (s_pulse_idx < DHT_PULSES) {
      s_pulses[s_pulse_idx] = (uint16_t)(us > 0xFFFFU ? 0xFFFFU : us);
      s_pulse_idx++;
    }
    s_seen_rise = 0U;
  }
}

/**
  * @brief  HAL 的 EXTI 回调（EXTI15_10_IRQHandler 里由 HAL 统一分发）。
  */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == DHT11_GPIO_PIN) {
    DHT11_EXTI_Handler();
  }
}
