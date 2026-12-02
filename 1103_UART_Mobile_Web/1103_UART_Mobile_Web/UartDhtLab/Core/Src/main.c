/**
  ******************************************************************************
  * @file    main.c
  * @brief   实验7 串口上报与手机网页监测 —— 主程序
  *
  *          分工：
  *            USART1 中断  -> 只把字节压进 128 B 队列（app_uart.c）
  *            EXTI15_10   -> 只把 PC13 高电平宽度记进 s_pulses[]（dht11.c）
  *            TIM6 1 Hz   -> 只做 秒/分/时 进位（softclock.c）
  *            TIM7 1 kHz  -> 只做数码管扫描消隐（seg7.c）
  *            主循环      -> 每次采样上发 ENV/ERR、解析电脑校时帧、局部刷新显示
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "board.h"
#include "lcd.h"
#include "lcdfont.h"
#include "dht11.h"
#include "seg7.h"
#include "softclock.h"
#include "app_uart.h"
#include "protocol.h"

#include <string.h>

/* Private define ------------------------------------------------------------*/
/* FSMC 片选控制寄存器：bank = 1..4，NE1..NE4 对应 BTCR[0..7] */
#define FSMC_BCR(bank)   (*(volatile uint32_t *)(0xA0000000UL + 8UL * ((bank) - 1U)))
#define FSMC_BTR(bank)   (*(volatile uint32_t *)(0xA0000004UL + 8UL * ((bank) - 1U)))

/* Private variables ---------------------------------------------------------*/
UART_HandleTypeDef huart1;
TIM_HandleTypeDef  htim6;
TIM_HandleTypeDef  htim7;

/* 显示缓存：内容没变就不重画，减少 FSMC 写次数 */
static char     s_last_time[9];      /* "hh:mm:ss" */
static char     s_last_date[22];     /* "yyyy-mm-dd Weekday" */
static char     s_last_temp[10];
static char     s_last_humi[10];
static uint8_t  s_last_status = 0xFFU;
static uint32_t s_last_ok = 0xFFFFFFFFUL;
static uint32_t s_last_err = 0xFFFFFFFFUL;
static uint32_t s_last_rx = 0xFFFFFFFFUL;
static uint32_t s_last_ack = 0xFFFFFFFFUL;
static uint32_t s_last_tx = 0xFFFFFFFFUL;
static uint8_t  s_last_sync = 0xFFU;

/* 上报用：上一次已经发出去的采样成功/失败计数，初值即“启动时已发 0 条” */
static uint32_t s_sent_ok;
static uint32_t s_sent_err;

/* 按键消抖 */
static uint8_t  s_key_state[3];      /* 1 = 上一次采样为按下 */
static uint32_t s_key_tick[3];
static uint8_t  s_key_hold[3];

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);
static void MX_TIM6_Init(void);
static void MX_TIM7_Init(void);
static void MX_FSMC_Init(void);

static void App_Keys(void);
static void App_DrawStatic(void);
static void App_DrawClock(uint8_t full);
static void App_DrawEnv(void);
static void App_DrawStatus(void);
static void App_DrawUart(void);
static void App_Report(void);

/* 无 printf 的整数转字符串（MicroLIB 下省约 10 KB 以上） */
static char *CatStr(char *dst, const char *src)
{
  while (*src != '\0') {
    *dst++ = *src++;
  }
  *dst = '\0';
  return dst;
}

/* 把 value 按至少 width 位补零追加到 dst 末尾 */
static char *CatNum(char *dst, uint32_t value, uint8_t width)
{
  char    tmp[12];
  uint8_t n = 0U;

  do {
    tmp[n++] = (char)('0' + (value % 10UL));
    value /= 10UL;
  } while ((value != 0UL) && (n < sizeof(tmp)));

  while (n < width) {
    tmp[n++] = '0';
  }
  while (n > 0U) {
    *dst++ = tmp[--n];
  }
  *dst = '\0';
  return dst;
}

/* "hh:mm:ss" */
static void FormatTime(char *buf, const SoftClock *c)
{
  char *p = buf;

  p = CatNum(p, c->hour, 2U);   *p++ = ':';
  p = CatNum(p, c->minute, 2U); *p++ = ':';
  (void)CatNum(p, c->second, 2U);
}

/* "yyyy-mm-dd Weekday" */
static void FormatDate(char *buf, const SoftClock *c)
{
  char *p = buf;

  p = CatNum(p, 2000UL + c->year, 4U); *p++ = '-';
  p = CatNum(p, c->month, 2U);         *p++ = '-';
  p = CatNum(p, c->day, 2U);           *p++ = ' ';
  (void)CatStr(p, SoftClock_WeekName(c->week));
}

/**
  * @brief  主函数
  */
int main(void)
{
  HAL_Init();
  SystemClock_Config();

  DWT_Init();                       /* DHT11 脉宽测量用 CYCCNT */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  MX_FSMC_Init();
  MX_TIM6_Init();
  MX_TIM7_Init();

  LCD_Init();
  LCD_Clear(LCD_WHITE);
  LCD_Fill(0, LCD_SPLIT_Y, LCD_WIDTH - 1, LCD_HEIGHT - 1, LCD_BLUE);

  SEG7_Init();
  SoftClock_Init();
  AppUART_Init();
  DHT11_Init();

  (void)HAL_TIM_Base_Start_IT(&htim6);
  (void)HAL_TIM_Base_Start_IT(&htim7);

  App_DrawStatic();
  App_DrawClock(1U);
  App_DrawEnv();
  App_DrawStatus();
  App_DrawUart();

  while (1) {
    AppUART_Task();                 /* 每轮最多取 1 字节：探测 / 校时帧 / 回 ACK */
    DHT11_Task();                   /* 非阻塞状态机：21 ms 拉低 → 等 41 个脉宽 */
    App_Report();                   /* 采样计数变了就发一帧 ENV 或 ERR */
    App_Keys();                     /* PE0/PE1/PE2 调时/分/秒 */

    App_DrawClock(0U);
    App_DrawEnv();
    App_DrawStatus();
    App_DrawUart();
  }
}

/**
  * @brief  静态标题与提示，只在启动时画一次
  */
static void App_DrawStatic(void)
{
  static const char *title = "USART Web Uplink + DHT11";

  LCD_ShowString((uint16_t)((LCD_WIDTH - 27 * 8) / 2), TITLE_Y,
                 title, LCD_FONT_16, LCD_BLUE, LCD_WHITE, 0U);

  LCD_ShowString(16U, TEMP_Y, "Temp:", LCD_FONT_24, LCD_WHITE, LCD_BLUE, 0U);
  LCD_ShowString(16U, HUMI_Y, "Humi:", LCD_FONT_24, LCD_WHITE, LCD_BLUE, 0U);

  LCD_ShowString((uint16_t)(16 + 14 * 8), STATUS_Y, "ok=0 err=0",
                 LCD_FONT_16, LCD_WHITE, LCD_BLUE, 0U);
  LCD_ShowString(16U, (uint16_t)(STATUS_Y + 16), "PE0:H  PE1:M  PE2:S",
                 LCD_FONT_16, LCD_GRAY, LCD_BLUE, 0U);
}

/**
  * @brief  时间行与日期行局部刷新
  * @param  full 1 = 强制重画
  */
static void App_DrawClock(uint8_t full)
{
  char      buf[9];
  char      date[22];
  SoftClock c;

  if ((g_clock_changed == 0U) && (g_clock_tick == 0U) && (full == 0U)) {
    return;
  }
  g_clock_tick    = 0U;
  g_clock_changed = 0U;

  c.year   = g_clock.year;
  c.month  = g_clock.month;
  c.day    = g_clock.day;
  c.week   = g_clock.week;
  c.hour   = g_clock.hour;
  c.minute = g_clock.minute;
  c.second = g_clock.second;

  FormatTime(buf, &c);
  if (strcmp(buf, s_last_time) != 0) {
    (void)strcpy(s_last_time, buf);
    LCD_Fill(0U, TIME_Y, LCD_WIDTH - 1, (uint16_t)(TIME_Y + 31), LCD_GREEN);
    /* 8 字符 * 16 = 128，居中 */
    LCD_ShowString((uint16_t)((LCD_WIDTH - 8 * 16) / 2), TIME_Y, buf,
                   LCD_FONT_32, LCD_RED, LCD_GREEN, 0U);
  }

  FormatDate(date, &c);
  if (strcmp(date, s_last_date) != 0) {
    (void)strcpy(s_last_date, date);
    /* 先清整行，避免 "Wednesday" 换成 "Monday" 后留下残影 */
    LCD_Fill(0U, DATE_Y, LCD_WIDTH - 1, (uint16_t)(DATE_Y + 15), LCD_WHITE);
    LCD_ShowString((uint16_t)((LCD_WIDTH - 19 * 8) / 2), DATE_Y, date,
                   LCD_FONT_16, LCD_BLUE, LCD_WHITE, 0U);
  }

  SEG7_SetTime(c.hour, c.minute, c.second);
}

/**
  * @brief  温湿度两行
  */
static void App_DrawEnv(void)
{
  char    buf[14];
  char   *p;

  if (dht11.valid == 0U) {
    if (strcmp(s_last_temp, "--.- C") != 0) {
      (void)strcpy(s_last_temp, "--.- C");
      LCD_ShowString((uint16_t)(TEMP_X + 72), TEMP_Y, "--.- C",
                     LCD_FONT_24, LCD_GRAY, LCD_BLUE, 0U);
    }
    if (strcmp(s_last_humi, "--.- %RH") != 0) {
      (void)strcpy(s_last_humi, "--.- %RH");
      LCD_ShowString((uint16_t)(HUMI_X + 72), HUMI_Y, "--.- %RH",
                     LCD_FONT_24, LCD_GRAY, LCD_BLUE, 0U);
    }
    return;
  }

  p = buf;
  p = CatNum(p, dht11.temperature, 2U);
  *p++ = '.';
  p = CatNum(p, dht11.temp_frac, 1U);
  (void)CatStr(p, " C ");
  if (strcmp(buf, s_last_temp) != 0) {
    (void)strcpy(s_last_temp, buf);
    LCD_ShowString((uint16_t)(TEMP_X + 72), TEMP_Y, buf,
                   LCD_FONT_24, LCD_WHITE, LCD_BLUE, 0U);
  }

  p = buf;
  p = CatNum(p, dht11.humidity, 2U);
  *p++ = '.';
  p = CatNum(p, (dht11.raw[0] != 0U) ? dht11.raw[1] % 10U : 0U, 1U);
  (void)CatStr(p, " %RH");
  if (strcmp(buf, s_last_humi) != 0) {
    (void)strcpy(s_last_humi, buf);
    LCD_ShowString((uint16_t)(HUMI_X + 72), HUMI_Y, buf,
                   LCD_FONT_24, LCD_WHITE, LCD_BLUE, 0U);
  }
}

/**
  * @brief  DHT11 状态行：状态码文字 + 成功/失败计数
  */
static void App_DrawStatus(void)
{
  static const char *texts[4] = {
    "DHT11: OK      ",
    "DHT11: TIME OUT",
    "DHT11: BAD PULSE",
    "DHT11: CHECKSUM ERR"
  };
  uint8_t  st = dht11.status;
  uint16_t color;
  char     buf[12];
  char    *p;

  if (st > 3U) {
    st = DHT11_ERR_TIMEOUT;
  }

  if ((st != s_last_status) || (dht11.successes != s_last_ok) || (dht11.failures != s_last_err)) {
    s_last_status = st;
    s_last_ok     = dht11.successes;
    s_last_err    = dht11.failures;

    color = (st == DHT11_OK) ? LCD_GREEN : LCD_RED;
    LCD_ShowString(STATUS_X, STATUS_Y, texts[st], LCD_FONT_16, color, LCD_BLUE, 0U);

    p = buf;
    p = CatStr(p, "ok=");
    p = CatNum(p, dht11.successes, 1U);
    p = CatStr(p, " err=");
    (void)CatNum(p, dht11.failures, 1U);
    LCD_ShowString((uint16_t)(STATUS_X + 14 * 8), STATUS_Y, buf,
                   LCD_FONT_16, LCD_WHITE, LCD_BLUE, 0U);
  }
}

/**
  * @brief  串口统计行：收/发字节与 ACK 数，以及最近一次校时结果
  */
static void App_DrawUart(void)
{
  char     buf[30];
  char    *p;
  uint8_t  sync = AppUART_LastAckResult();

  if ((g_uart_stats.bytes == s_last_rx) && (g_uart_stats.acks == s_last_ack) &&
      (g_uart_stats.tx_frames == s_last_tx) && (sync == s_last_sync)) {
    return;
  }
  s_last_rx   = g_uart_stats.bytes;
  s_last_ack  = g_uart_stats.acks;
  s_last_tx   = g_uart_stats.tx_frames;
  s_last_sync = sync;

  p = buf;
  p = CatStr(p, "rx=");
  p = CatNum(p, g_uart_stats.bytes, 1U);
  p = CatStr(p, " ack=");
  p = CatNum(p, g_uart_stats.acks, 1U);
  p = CatStr(p, " tx=");
  (void)CatNum(p, g_uart_stats.tx_frames, 1U);

  LCD_ShowString((uint16_t)(16 + 5 * 8), (uint16_t)(STATUS_Y - 24), buf,
                 LCD_FONT_16, LCD_YELLOW, LCD_BLUE, 0U);

  if (g_uart_stats.acks != 0U) {
    LCD_ShowString((uint16_t)(LCD_WIDTH - 11 * 8), (uint16_t)(STATUS_Y - 24),
                   (sync == 0U) ? "SYNC OK " : "SYNC NG ",
                   LCD_FONT_16, (sync == 0U) ? LCD_GREEN : LCD_RED, LCD_BLUE, 0U);
  }
}

/**
  * @brief  上报任务：DHT11 每完成一次读取计数 +1，
  *         这里把“计数变化”翻译成一帧 ENV（成功）或 ERR（失败）。
  */
static void App_Report(void)
{
  uint32_t seq;

  if ((dht11.successes == s_sent_ok) && (dht11.failures == s_sent_err)) {
    return;
  }
  s_sent_ok  = dht11.successes;
  s_sent_err = dht11.failures;
  seq = s_sent_ok + s_sent_err;

  if (dht11.status == DHT11_OK) {
    AppUART_SendEnv(dht11.temperature, dht11.temp_frac,
                    dht11.humidity, (uint8_t)(dht11.raw[1] % 10U), seq);
  } else {
    uint8_t code = PROTO_ERR_TIMEOUT;

    if (dht11.status == DHT11_ERR_PULSE) {
      code = PROTO_ERR_PULSE;
    } else if (dht11.status == DHT11_ERR_CHECKSUM) {
      code = PROTO_ERR_CHECKSUM;
    }
    AppUART_SendErr(code, seq);
  }
}

/**
  * @brief  TIM 更新中断回调：TIM6 走秒，TIM7 走数码管扫描
  *         少了它时钟就不走、数码管也不刷新，所以必须放在 main.c 里
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  if (htim->Instance == TIM6) {
    SoftClock_OnTimerIRQ();
  } else if (htim->Instance == TIM7) {
    SEG7_ScanTick();
  }
}

/**
  * @brief  三个按键：按下沿开始计时，松开时若已稳定 >= 20 ms 则 +1
  */
static void App_Keys(void)
{
  GPIO_TypeDef *ports[3] = { KEY_HOUR_PORT, KEY_MIN_PORT, KEY_SEC_PORT };
  uint16_t      pins[3]  = { KEY_HOUR_PIN, KEY_MIN_PIN, KEY_SEC_PIN };
  uint8_t       fields[3] = { CLOCK_ADJ_HOUR, CLOCK_ADJ_MINUTE, CLOCK_ADJ_SECOND };
  uint8_t       i;
  uint32_t      now = HAL_GetTick();

  for (i = 0U; i < 3U; i++) {
    uint8_t down = (HAL_GPIO_ReadPin(ports[i], pins[i]) == GPIO_PIN_RESET) ? 1U : 0U;

    if (down != 0U) {
      if (s_key_state[i] == 0U) {
        s_key_state[i] = 1U;
        s_key_tick[i]  = now;
        s_key_hold[i]  = 0U;
      } else if ((now - s_key_tick[i]) >= 20U) {
        s_key_hold[i] = 1U;
      }
    } else {
      if ((s_key_state[i] != 0U) && (s_key_hold[i] != 0U)) {
        SoftClock_Adjust(fields[i], 1);
        s_last_status = 0xFFU;      /* 让状态行下一轮重画 */
      }
      s_key_state[i] = 0U;
      s_key_hold[i]  = 0U;
    }
  }
}

/**
  * @brief  System Clock Configuration
  *         HSE 8 MHz -> PLL -> SYSCLK 168 MHz, APB1 42 MHz, APB2 84 MHz
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState            = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource       = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM            = 8U;
  RCC_OscInitStruct.PLL.PLLN            = 336U;
  RCC_OscInitStruct.PLL.PLLP            = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ            = 7U;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK |
                                     RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;      /* 42 MHz，TIM6 84 MHz */
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;      /* 84 MHz */
  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK) {
    Error_Handler();
  }
}

/**
  * @brief  USART1：PA9 TX / PA10 RX，115200 8N1 无流控
  */
static void MX_USART1_UART_Init(void)
{
  huart1.Instance          = USART1;
  huart1.Init.BaudRate     = 115200U;
  huart1.Init.WordLength   = UART_WORDLENGTH_8B;
  huart1.Init.StopBits     = UART_STOPBITS_1;
  huart1.Init.Parity       = UART_PARITY_NONE;
  huart1.Init.Mode         = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl    = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_UART_Init(&huart1) != HAL_OK) {
    Error_Handler();
  }
}

/**
  * @brief  TIM6：84 MHz / (8399+1) / (9999+1) = 1 Hz
  */
static void MX_TIM6_Init(void)
{
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  htim6.Instance               = TIM6;
  htim6.Init.Prescaler         = 8399U;
  htim6.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim6.Init.Period            = 9999U;
  htim6.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim6.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim6) != HAL_OK) {
    Error_Handler();
  }

  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim6, &sMasterConfig) != HAL_OK) {
    Error_Handler();
  }
}

/**
  * @brief  TIM7：84 MHz / (83+1) / (999+1) = 1 kHz，数码管扫描节拍
  */
static void MX_TIM7_Init(void)
{
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  htim7.Instance               = TIM7;
  htim7.Init.Prescaler         = 83U;
  htim7.Init.CounterMode       = TIM_COUNTERMODE_UP;
  htim7.Init.Period            = 999U;
  htim7.Init.ClockDivision     = TIM_CLOCKDIVISION_DIV1;
  htim7.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_Base_Init(&htim7) != HAL_OK) {
    Error_Handler();
  }

  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode     = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim7, &sMasterConfig) != HAL_OK) {
    Error_Handler();
  }
}

/**
  * @brief  FSMC：NE4 挂 ILI9341（A6 = RS），NE3 挂数码管锁存
  *         BCR/ BTR 直接写寄存器，避免 HAL_SRAM/NOR 模块再占几 KB 代码
  */
static void MX_FSMC_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_FSMC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOG_CLK_ENABLE();

  /* PD0/PD1 = D2/D3, PD4 = NOE, PD5 = NWE, PD8..PD10 = D13..D15,
     PD14/PD15 = D0/D1 */
  GPIO_InitStruct.Pin       = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5 |
                              GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 |
                              GPIO_PIN_14 | GPIO_PIN_15;
  GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull      = GPIO_NOPULL;
  GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FSMC;
  HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

  /* PE7..PE15 = D4..D12 */
  GPIO_InitStruct.Pin       = GPIO_PIN_7 | GPIO_PIN_8 | GPIO_PIN_9 | GPIO_PIN_10 |
                              GPIO_PIN_11 | GPIO_PIN_12 | GPIO_PIN_13 |
                              GPIO_PIN_14 | GPIO_PIN_15;
  GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull      = GPIO_NOPULL;
  GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FSMC;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /* PF12 = A6（接 LCD 的 RS） */
  GPIO_InitStruct.Pin       = GPIO_PIN_12;
  GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull      = GPIO_NOPULL;
  GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FSMC;
  HAL_GPIO_Init(GPIOF, &GPIO_InitStruct);

  /* PG10 = NE3（数码管）, PG12 = NE4（LCD） */
  GPIO_InitStruct.Pin       = GPIO_PIN_10 | GPIO_PIN_12;
  GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull      = GPIO_NOPULL;
  GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF12_FSMC;
  HAL_GPIO_Init(GPIOG, &GPIO_InitStruct);

  /* 16 位异步 SRAM 模式：MBKEN | MUXEN | MWID16 | WREN | EXTMOD 关闭 */
  FSMC_BCR(3) = 0x00001013UL;    /* NE3：数码管 */
  FSMC_BCR(4) = 0x00001013UL;    /* NE4：LCD */

  /* NE3：ADDSET=3, DATAST=10；NE4：ADDSET=3, DATAST=30（ILI9341 较慢） */
  FSMC_BTR(3) = 0x00000A03UL;
  FSMC_BTR(4) = 0x00001E03UL;
}

/**
  * @brief  GPIO：按键 PE0..PE2 上拉输入，DHT11 PC13 开漏输出 + EXTI
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();

  /* 按键：上拉输入，按下为低 */
  GPIO_InitStruct.Pin  = KEY_HOUR_PIN | KEY_MIN_PIN | KEY_SEC_PIN;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  /* DHT11 数据线：先输出高（总线空闲），读的时候再切成 EXTI */
  HAL_GPIO_WritePin(DHT11_GPIO_PORT, DHT11_GPIO_PIN, GPIO_PIN_SET);
  GPIO_InitStruct.Pin   = DHT11_GPIO_PIN;
  GPIO_InitStruct.Mode  = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull  = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  HAL_GPIO_Init(DHT11_GPIO_PORT, &GPIO_InitStruct);

  HAL_NVIC_SetPriority(DHT11_EXTI_IRQn, 1U, 0U);
  HAL_NVIC_EnableIRQ(DHT11_EXTI_IRQn);
}

/**
  * @brief  出错死循环（调试时在此打断点）
  */
void Error_Handler(void)
{
  __disable_irq();
  while (1) {
  }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  (void)file;
  (void)line;
}
#endif /* USE_FULL_ASSERT */
