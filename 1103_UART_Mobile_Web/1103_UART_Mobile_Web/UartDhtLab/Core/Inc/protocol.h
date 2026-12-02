/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    protocol.h
  * @brief   实验7 串口上报协议：上行 ENV / ERR / TIME-ACK，下行探测与七字节校时
  *
  *  上行帧（设备 -> 电脑），长度字段定界：
  *      +------+------+-----+------------------+-----+
  *      | 0xA5 | TYPE | LEN | payload[LEN]     | SUM |
  *      +------+------+-----+------------------+-----+
  *      SUM = (0xA5 + TYPE + LEN + payload 各字节) & 0xFF
  *
  *      ENV (0x01, LEN=9)：flags[0]=有效, +1 温度整数, +2 温度小数,
  *                         +3 湿度整数, +4 湿度小数, +5..8 采集序号(小端)
  *      ERR (0x02, LEN=5)：错误码, 采集序号(小端 4 字节)
  *      ACK (0x03, LEN=9)：结果码, 应答序号(小端 2 字节),
  *                         年(2000+), 月, 日, 时, 分, 秒
  *
  *  下行（电脑 -> 设备）：
  *      0xFF 单独一个字节 = 探测，设备立刻回一帧 ACK(结果=INVALID)，
  *      电脑据此确认“字节边界已对齐”；随后 300 ms 内发 7 字节
  *      [年, 月, 日, 时, 分, 秒, 校验]，校验 = 前 6 字节异或 0x5A，
  *      设备整帧校验通过才写时钟，再回 ACK(结果=OK 或失败原因)。
  *      0xFF 只在帧边界有意义，7 字节数据内部允许出现任意值。
  ******************************************************************************
  */
/* USER CODE END Header */

#ifndef __PROTOCOL_H
#define __PROTOCOL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "stm32f4xx_hal.h"
#include "softclock.h"

/* 上行帧头与类型 */
#define PROTO_MAGIC             0xA5U
#define PROTO_TYPE_ENV          0x01U
#define PROTO_TYPE_ERR          0x02U
#define PROTO_TYPE_ACK          0x03U

/* ENV / ERR / ACK 的负载长度 */
#define PROTO_ENV_LEN           9U
#define PROTO_ERR_LEN           5U
#define PROTO_ACK_LEN           9U

/* 单帧最大长度：头 + 类型 + 长度 + 负载 + 校验 */
#define PROTO_MAX_FRAME         16U

/* 下行探测字节与七字节校时帧 */
#define PROTO_PROBE             0xFFU
#define PROTO_TIME_LEN          7U
#define PROTO_TIME_XOR          0x5AU
#define PROTO_TIME_WINDOW_MS    300U    /* 探测后等待七字节数据的时间窗 */

/* 传感器错误码（ERR 帧第 1 个负载字节） */
#define PROTO_ERR_TIMEOUT       1U
#define PROTO_ERR_PULSE         2U
#define PROTO_ERR_CHECKSUM      3U

/* ACK 结果码 */
#define PROTO_ACK_OK            0U      /* 校时成功 */
#define PROTO_ACK_INVALID       1U      /* 探测应答 / 日期字段非法 */
#define PROTO_ACK_CHECKSUM      2U      /* 七字节帧校验错 */
#define PROTO_ACK_TIMEOUT       3U      /* 帧内字节间隔超时 */

uint8_t Proto_Checksum(const uint8_t *buf, uint8_t len);

/* 上行组帧：返回整帧长度，写入 out（至少 PROTO_MAX_FRAME 字节） */
uint8_t Proto_BuildEnv(uint8_t *out, uint8_t temp_i, uint8_t temp_f,
                       uint8_t humi_i, uint8_t humi_f, uint32_t seq);
uint8_t Proto_BuildErr(uint8_t *out, uint8_t code, uint32_t seq);
uint8_t Proto_BuildAck(uint8_t *out, uint8_t result, uint16_t ack_seq,
                       const SoftClock *now);

/* 由日期求星期：1 = 星期一 … 7 = 星期日（2000-01-01 为星期六） */
uint8_t Proto_Weekday(uint8_t year, uint8_t month, uint8_t day);

/* 七字节校时帧校验：返回 0 = 合法，1 = 校验字节错，2 = 字段越界 */
uint8_t Proto_CheckTimeFrame(const uint8_t *f);

#ifdef __cplusplus
}
#endif

#endif /* __PROTOCOL_H */
