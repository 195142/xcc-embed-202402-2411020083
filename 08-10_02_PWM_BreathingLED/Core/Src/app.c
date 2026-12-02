/**
  * @file    app.c
  * @brief   08-10_02 PWM 呼吸灯 —— 应用层实现（常亮/闪烁/呼吸三模式 + 按键切换）
  *
  * 程序结构（对应实验指导书“六、程序结构要求”）：
  *   EXTI0 中断 + HAL_GPIO_EXTI_Callback：只记录候选事件（s_key_evt=1）
  *   TIM6 更新中断 + HAL_TIM_PeriodElapsedCallback：只累加 1 ms 节拍
  *   主循环 App_Task()：取事件、消抖、切换模式、按时间更新 CCR1
  *   TIM10 硬件：持续输出 10 kHz PWM，改 CCR1 只改占空比
  */
#include "app.h"
#include "tim.h"

/* 中断与主循环共享数据（volatile 只保证“取内存”，不保证原子性，
 * 读+清必须放在短临界区里） */
static volatile uint32_t s_ms_tick = 0;
static volatile uint8_t  s_key_evt  = 0;

/* 灯效状态 */
static app_mode_t s_mode       = APP_MODE_STEADY;
static uint16_t   s_ccr        = 0;
static int8_t     s_breath_dir = 1;
static uint32_t   s_mode_ms    = 0;
static uint32_t   s_breath_ms  = 0;
static uint8_t    s_blink_on   = 1;

/* 按键状态机 */
typedef enum {
  KEY_IDLE = 0,
  KEY_PRESS_WAIT,
  KEY_HELD,
  KEY_RELEASE_WAIT
} key_state_t;
static key_state_t s_key_state = KEY_IDLE;
static uint32_t    s_key_ms    = 0;

/* 内部函数声明 */
static void    App_Apply(uint16_t ccr);
static void    App_EnterMode(app_mode_t mode);
static void    App_NextMode(void);
static void    App_KeyTask(uint32_t now);
static void    App_EffectTask(uint32_t now);
static uint8_t App_TakeKeyEvent(void);
static uint8_t App_KeyIsPressed(void);

/* 对外接口 */
void App_Init(void)
{
  s_ms_tick = 0;
  s_key_evt = 0;

  HAL_TIM_Base_Start_IT(&htim6);              /* TIM6 更新中断（1 ms 节拍） */
  HAL_TIM_PWM_Start(&htim10, TIM_CHANNEL_1);  /* TIM10_CH1 PWM 输出 */

  App_EnterMode(APP_MODE_STEADY);             /* 上电默认：常亮 */
}

void App_Task(void)
{
  uint32_t now = s_ms_tick;
  App_KeyTask(now);
  App_EffectTask(now);
}

app_mode_t App_GetMode(void)
{
  return s_mode;
}

/* 中断回调（全工程各只有一份） */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM6) {
    s_ms_tick++;
  }
}

void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  if (GPIO_Pin == KEY_Pin) {
    s_key_evt = 1;
  }
}

/* 取走并清零候选事件（短临界区：保存/恢复 PRIMASK） */
static uint8_t App_TakeKeyEvent(void)
{
  uint8_t  evt;
  uint32_t primask = __get_PRIMASK();

  __disable_irq();
  evt       = s_key_evt;
  s_key_evt = 0;
  __set_PRIMASK(primask);

  return evt;
}

/* 读按键电平：上拉输入，按下为低 */
static uint8_t App_KeyIsPressed(void)
{
  return (HAL_GPIO_ReadPin(KEY_GPIO_Port, KEY_Pin) == GPIO_PIN_RESET) ? 1u : 0u;
}

/* 写 CCR1 */
static void App_Apply(uint16_t ccr)
{
  __HAL_TIM_SET_COMPARE(&htim10, TIM_CHANNEL_1, ccr);
}

/* 进入模式：重置亮度、方向与计时基准 */
static void App_EnterMode(app_mode_t mode)
{
  uint32_t now = s_ms_tick;

  s_mode       = mode;
  s_mode_ms    = now;
  s_breath_ms  = now;
  s_breath_dir = 1;
  s_blink_on   = 1;

  switch (mode) {
    case APP_MODE_STEADY:
      s_ccr = APP_PWM_MAX;
      App_Apply(s_ccr);
      break;
    case APP_MODE_BLINK:
      s_ccr = APP_PWM_MAX;
      App_Apply(s_ccr);
      break;
    case APP_MODE_BREATH:
      s_ccr = APP_PWM_MIN;
      App_Apply(s_ccr);
      break;
    default:
      break;
  }
}

/* 模式循环：常亮 -> 闪烁 -> 呼吸 -> 常亮 */
static void App_NextMode(void)
{
  app_mode_t next;

  switch (s_mode) {
    case APP_MODE_STEADY: next = APP_MODE_BLINK;  break;
    case APP_MODE_BLINK:  next = APP_MODE_BREATH; break;
    default:              next = APP_MODE_STEADY; break;
  }

  App_EnterMode(next);
}

/* 按键任务：非阻塞状态机（20 ms 消抖，按住只切一次） */
static void App_KeyTask(uint32_t now)
{
  if (App_TakeKeyEvent()) {
    if (s_key_state == KEY_IDLE) {
      s_key_state = KEY_PRESS_WAIT;
      s_key_ms    = now;
    }
  }

  switch (s_key_state) {
    case KEY_PRESS_WAIT:
      if (App_KeyIsPressed() == 0u) {
        s_key_state = KEY_IDLE;
      } else if ((uint32_t)(now - s_key_ms) >= APP_KEY_DEBOUNCE_MS) {
        s_key_state = KEY_HELD;
        App_NextMode();
      }
      break;

    case KEY_HELD:
      if (App_KeyIsPressed() == 0u) {
        s_key_state = KEY_RELEASE_WAIT;
        s_key_ms    = now;
      }
      break;

    case KEY_RELEASE_WAIT:
      if (App_KeyIsPressed() != 0u) {
        s_key_state = KEY_HELD;
      } else if ((uint32_t)(now - s_key_ms) >= APP_KEY_DEBOUNCE_MS) {
        s_key_state = KEY_IDLE;
      }
      break;

    case KEY_IDLE:
    default:
      break;
  }
}

/* 灯效任务：按模式和 1 ms 节拍更新 CCR1 */
static void App_EffectTask(uint32_t now)
{
  switch (s_mode) {
    case APP_MODE_STEADY:
      break;

    case APP_MODE_BLINK:
      if ((uint32_t)(now - s_mode_ms) >= APP_BLINK_HALF_MS) {
        s_mode_ms += APP_BLINK_HALF_MS;
        s_blink_on = (uint8_t)(!s_blink_on);
        App_Apply(s_blink_on ? APP_PWM_MAX : APP_PWM_MIN);
      }
      break;

    case APP_MODE_BREATH: {
      if ((uint32_t)(now - s_breath_ms) >= APP_BREATH_INTERVAL_MS) {
        int32_t next;

        s_breath_ms += APP_BREATH_INTERVAL_MS;
        next = (int32_t)s_ccr + (int32_t)s_breath_dir * (int32_t)APP_BREATH_STEP;

        if (next >= (int32_t)APP_PWM_MAX) {
          next         = (int32_t)APP_PWM_MAX;
          s_breath_dir = -1;
        } else if (next <= (int32_t)APP_PWM_MIN) {
          next         = (int32_t)APP_PWM_MIN;
          s_breath_dir = 1;
        }

        s_ccr = (uint16_t)next;
        App_Apply(s_ccr);
      }
      break;
    }

    default:
      break;
  }
}
