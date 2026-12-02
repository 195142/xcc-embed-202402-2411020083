#ifndef __APP_H
#define __APP_H

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

/* PWM 取值范围：ARR=799，CCR1 可写 0~800（0% ~ 100% 有效低电平占空比） */
#define APP_PWM_MAX              800u
#define APP_PWM_MIN              0u

/* 按键消抖与闪烁参数 */
#define APP_KEY_DEBOUNCE_MS      20u
#define APP_BLINK_HALF_MS        500u

/* 呼吸速度开关：0=2s 基础版，1=4s 改速版（只改更新间隔，不动 TIM6/TIM10） */
#ifndef APP_BREATH_4S
#define APP_BREATH_4S            0
#endif
#if (APP_BREATH_4S == 1)
  #define APP_BREATH_INTERVAL_MS 10u
#else
  #define APP_BREATH_INTERVAL_MS 5u
#endif
#define APP_BREATH_STEP          4u

typedef enum {
  APP_MODE_STEADY = 0,
  APP_MODE_BLINK,
  APP_MODE_BREATH
} app_mode_t;

void       App_Init(void);
void       App_Task(void);
app_mode_t App_GetMode(void);

#ifdef __cplusplus
}
#endif

#endif /* __APP_H */
