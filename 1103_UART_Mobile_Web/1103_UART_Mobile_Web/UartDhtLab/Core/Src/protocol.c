/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    protocol.c
  * @brief   实验7 串口上报协议的组帧与校验（纯函数，便于单独测试）
  ******************************************************************************
  */
/* USER CODE END Header */

#include "protocol.h"

static uint8_t Proto_PutSum(uint8_t *out, uint8_t len)
{
  out[len] = Proto_Checksum(out, len);
  return (uint8_t)(len + 1U);
}

uint8_t Proto_Checksum(const uint8_t *buf, uint8_t len)
{
  uint16_t sum = 0U;
  uint8_t  i;

  for (i = 0U; i < len; i++) {
    sum = (uint16_t)(sum + buf[i]);
  }
  return (uint8_t)(sum & 0xFFU);
}

uint8_t Proto_BuildEnv(uint8_t *out, uint8_t temp_i, uint8_t temp_f,
                       uint8_t humi_i, uint8_t humi_f, uint32_t seq)
{
  uint8_t n = 0U;

  out[n++] = PROTO_MAGIC;
  out[n++] = PROTO_TYPE_ENV;
  out[n++] = PROTO_ENV_LEN;
  out[n++] = 0x01U;                     /* flags：bit0 = 数据有效 */
  out[n++] = temp_i;
  out[n++] = (uint8_t)(temp_f % 10U);
  out[n++] = humi_i;
  out[n++] = (uint8_t)(humi_f % 10U);
  out[n++] = (uint8_t)(seq & 0xFFU);
  out[n++] = (uint8_t)((seq >> 8) & 0xFFU);
  out[n++] = (uint8_t)((seq >> 16) & 0xFFU);
  out[n++] = (uint8_t)((seq >> 24) & 0xFFU);
  return Proto_PutSum(out, n);
}

uint8_t Proto_BuildErr(uint8_t *out, uint8_t code, uint32_t seq)
{
  uint8_t n = 0U;

  out[n++] = PROTO_MAGIC;
  out[n++] = PROTO_TYPE_ERR;
  out[n++] = PROTO_ERR_LEN;
  out[n++] = code;
  out[n++] = (uint8_t)(seq & 0xFFU);
  out[n++] = (uint8_t)((seq >> 8) & 0xFFU);
  out[n++] = (uint8_t)((seq >> 16) & 0xFFU);
  out[n++] = (uint8_t)((seq >> 24) & 0xFFU);
  return Proto_PutSum(out, n);
}

uint8_t Proto_BuildAck(uint8_t *out, uint8_t result, uint16_t ack_seq,
                       const SoftClock *now)
{
  uint8_t n = 0U;

  out[n++] = PROTO_MAGIC;
  out[n++] = PROTO_TYPE_ACK;
  out[n++] = PROTO_ACK_LEN;
  out[n++] = result;
  out[n++] = (uint8_t)(ack_seq & 0xFFU);
  out[n++] = (uint8_t)((ack_seq >> 8) & 0xFFU);
  out[n++] = now->year;
  out[n++] = now->month;
  out[n++] = now->day;
  out[n++] = now->hour;
  out[n++] = now->minute;
  out[n++] = now->second;
  return Proto_PutSum(out, n);
}

static uint8_t Proto_IsLeap(uint16_t y)
{
  return (uint8_t)((((y % 4U) == 0U) && ((y % 100U) != 0U)) || ((y % 400U) == 0U));
}

uint8_t Proto_Weekday(uint8_t year, uint8_t month, uint8_t day)
{
  static const uint8_t mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  uint16_t y = (uint16_t)(2000U + year);
  uint32_t days = 0U;
  uint16_t yy;
  uint8_t  m;

  for (yy = 2000U; yy < y; yy++) {
    days += Proto_IsLeap(yy) ? 366U : 365U;
  }
  for (m = 1U; m < month; m++) {
    days += mdays[m - 1U];
    if ((m == 2U) && (Proto_IsLeap(y) != 0U)) {
      days++;
    }
  }
  days += (uint32_t)(day - 1U);

  /* 2000-01-01 是星期六，按 1 = 周一 … 7 = 周日 编号 */
  return (uint8_t)(((days + 5U) % 7U) + 1U);
}

/**
  * @brief  七字节校时帧：f[0..5] 日期时间，f[6] = f[0..5] 异或 0x5A。
  * @return 0 = 合法；1 = 校验字节错；2 = 字段越界（月/日/时/分/秒）
  */
uint8_t Proto_CheckTimeFrame(const uint8_t *f)
{
  uint8_t i;
  uint8_t x = 0U;

  for (i = 0U; i < 6U; i++) {
    x ^= f[i];
  }
  if ((uint8_t)(x ^ PROTO_TIME_XOR) != f[6]) {
    return 1U;
  }
  if ((f[1] < 1U) || (f[1] > 12U)) {
    return 2U;
  }
  if ((f[2] < 1U) || (f[2] > SoftClock_DaysInMonth(f[0], f[1]))) {
    return 2U;
  }
  if ((f[3] > 23U) || (f[4] > 59U) || (f[5] > 59U)) {
    return 2U;
  }
  return 0U;
}
