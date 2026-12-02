/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    main.c
  * @brief   STM32F407ZET6 实验：串口上报、DHT11/LCD 监测、手机网页数据源
  *
  * 硬件连接（星火 STM32F407 开发板）：
  *   DHT11 DATA  -> PC13（开漏输出 + 上拉，读取时释放总线）
  *   LCD         -> FSMC NE4：命令 0x6C00007E，数据 0x6C000080（16 位总线）
  *   数码管      -> FSMC NE3：低字节 Seg_a~dp，高字节 DS_Bit1~6（74HC573 锁存）
  *   按键        -> PE0=时 / PE1=分 / PE2=秒（下降沿，上拉）
  *   USART1      -> PA9/PA10，115200-8-N-1
  *
  * 串口协议（文本行，LF 结束）：
  *   上电：Hello World\r\n
  *   每收到 1 字节：ACK,<0~255>\r\n
  *   DHT11 成功：ENV,<seq>,<temp>.<dec>,<humi>.<dec>,OK\r\n
  *   DHT11 失败：ERR,DHT11,3\r\n
  *   校时结果：TIME,OK\r\n 或 TIME,INVALID\r\n
  *
  * 校时下行仍为 7 字节：YY MM DD WEEK HH MM SS
  *   0xFF 探测包：7 个 0xFF 会被判为 INVALID，用于恢复上位机与 MCU 的组包边界。
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "fsmc.h"
#include "tim.h"
#include "usart.h"

#include <stdio.h>
#include <string.h>

/* Private define ------------------------------------------------------------*/
/* ---------------- 串口协议 ---------------- */
#define PKT_LEN               7U
#define RX_QUEUE_SIZE         256U
#define TX_QUEUE_SIZE         1024U

/* ---------------- 显示 ---------------- */
#define LCD_W                 320U
#define LCD_H                 240U

#define COL_BG                0x0841U   /* 深蓝黑 */
#define COL_PANEL             0x10A2U
#define COL_WHITE             0xFFFFU
#define COL_CYAN              0x07FFU
#define COL_GREEN             0x07E0U
#define COL_RED               0xF800U
#define COL_GRAY              0x8410U
#define COL_YELLOW            0xFFE0U

/* LCD FSMC 地址：NE4，A6 作为 RS */
#define LCD_CMD_ADDR          (*(volatile uint16_t *)0x6C00007EUL)
#define LCD_DATA_ADDR         (*(volatile uint16_t *)0x6C000080UL)

/* 数码管锁存：NE3，低字节段码，高字节位选（低有效） */
#define SEG_LATCH_ADDR        (*(volatile uint16_t *)0x68000000UL)

/* DHT11 */
#define DHT11_PORT            GPIOC
#define DHT11_PIN             GPIO_PIN_13
#define DHT11_LOW()           HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, GPIO_PIN_RESET)
#define DHT11_HIGH()          HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, GPIO_PIN_SET)
#define DHT11_READ()          HAL_GPIO_ReadPin(DHT11_PORT, DHT11_PIN)

#define DHT11_INTERVAL_MS     2000U
#define KEY_DEBOUNCE_MS       50U

/* Private variables ---------------------------------------------------------*/
/* 软件时钟：无 RTC，掉电不保存；上电默认 2026-12-01 星期二 12:00:00 */
static uint8_t g_year  = 26;
static uint8_t g_month = 12;
static uint8_t g_day   = 1;
static uint8_t g_week  = 2;      /* 1=Mon ... 7=Sun */
static uint8_t g_hour  = 12;
static uint8_t g_min   = 0;
static uint8_t g_sec   = 0;

static volatile uint8_t g_time_changed = 0;
static volatile uint8_t g_date_dirty   = 1;
static volatile uint8_t g_env_dirty    = 1;

/* USART1 接收环形队列 */
static uint8_t rx_queue[RX_QUEUE_SIZE];
static volatile uint16_t rx_head = 0;
static volatile uint16_t rx_tail = 0;
static uint8_t rx_byte = 0;

/* USART1 发送环形队列：ACK 不能阻塞接收，否则连续 7 字节会 ORE */
static uint8_t tx_queue[TX_QUEUE_SIZE];
static volatile uint16_t tx_head = 0;
static volatile uint16_t tx_tail = 0;
static volatile uint8_t tx_busy = 0;

/* 7 字节校时包 */
static uint8_t packet[PKT_LEN];
static uint8_t pkt_pos = 0;
static uint8_t ack_cnt = 0;

/* DHT11 数据 */
static uint8_t g_temp = 0, g_temp_dec = 0;
static uint8_t g_humi = 0, g_humi_dec = 0;
static uint8_t g_dht11_ok = 0;
static uint8_t g_dht11_valid = 0;
static uint16_t g_env_seq = 1;

/* 数码管 */
static uint8_t seg_code[6];
static uint8_t seg_idx = 0;

static const char *const WEEK_NAME[7] = {
    "MON", "TUE", "WED", "THU", "FRI", "SAT", "SUN"
};

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);

static void DWT_Init(void);
static void DWT_Delay_us(uint32_t us);

static void LCD_Init(void);
static void LCD_WriteCmd(uint8_t cmd);
static void LCD_WriteData(uint8_t data);
static void LCD_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1);
static void LCD_FillRect(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color);
static void LCD_DrawChar(uint16_t x, uint16_t y, char ch, uint8_t scale,
                         uint16_t fg, uint16_t bg);
static void LCD_DrawString(uint16_t x, uint16_t y, const char *s, uint8_t scale,
                           uint16_t fg, uint16_t bg);
static void LCD_DrawStringCentered(uint16_t y, const char *s, uint8_t scale,
                                   uint16_t fg, uint16_t bg);

static void App_DrawStatic(void);
static void App_RefreshTime(void);
static void App_RefreshDate(void);
static void App_RefreshEnv(void);
static void App_RefreshStatus(void);

static uint8_t DHT11_WaitLevel(uint8_t level, uint16_t timeout_us);
static uint8_t DHT11_Read(uint8_t *humi, uint8_t *humi_dec,
                          uint8_t *temp, uint8_t *temp_dec);

static void Seg_Update(void);
static void Seg_Scan(void);

static void Uart_Send(const char *s);
static void Uart_KickTx(void);
static void Uart_SendAck(void);
static void Uart_SendEnv(void);
static void Uart_SendErr(void);
static void Uart_SendTime(uint8_t ok);
static uint8_t Packet_IsAllFF(const uint8_t *p);
static uint8_t Packet_Validate(const uint8_t *p);
static void Packet_Commit(const uint8_t *p);
static void Uart_ProcessQueue(void);

/* ========================================================================== */
/*                                  main                                      */
/* ========================================================================== */
int main(void)
{
  HAL_Init();
  SystemClock_Config();

  MX_GPIO_Init();
  MX_FSMC_Init();
  MX_USART1_UART_Init();
  MX_TIM6_Init();
  MX_TIM7_Init();

  /* USER CODE BEGIN 2 */
  DWT_Init();

  /* DHT11 总线释放 */
  DHT11_HIGH();

  /* LCD 与界面 */
  LCD_Init();
  App_DrawStatic();
  App_RefreshTime();
  App_RefreshDate();
  App_RefreshEnv();
  App_RefreshStatus();

  /* 上电提示：上位机用它识别复位，不能当作温度 */
  Uart_Send("Hello World\r\n");

  /* 1 Hz 软件时钟、1 kHz 数码管扫描 */
  Seg_Update();
  HAL_TIM_Base_Start_IT(&htim6);
  HAL_TIM_Base_Start_IT(&htim7);

  /* 首次接收 */
  HAL_UART_Receive_IT(&huart1, &rx_byte, 1);

  /* USER CODE END 2 */

  while (1)
  {
    /* 1. 串口：逐字节组包、ACK、校验、TIME 结果 */
    Uart_ProcessQueue();

    /* 2. 时间刷新 */
    if (g_time_changed)
    {
      g_time_changed = 0;
      Seg_Update();
      App_RefreshTime();
      if (g_date_dirty)
      {
        g_date_dirty = 0;
        App_RefreshDate();
      }
    }

    /* 3. DHT11 每 2 s 采集一次；失败保留上次有效值 */
    {
      static uint32_t last_dht = 0;
      uint32_t now = HAL_GetTick();

      if ((uint32_t)(now - last_dht) >= DHT11_INTERVAL_MS)
      {
        uint8_t h, hd, t, td;
        uint8_t ok;

        last_dht = now;

        /* DHT11 对时序敏感，采集期间暂停两个定时器中断，UART 接收保持开启 */
        HAL_TIM_Base_Stop_IT(&htim6);
        HAL_TIM_Base_Stop_IT(&htim7);

        ok = DHT11_Read(&h, &hd, &t, &td);

        HAL_TIM_Base_Start_IT(&htim6);
        HAL_TIM_Base_Start_IT(&htim7);

        if (ok)
        {
          g_humi = h;
          g_humi_dec = hd;
          g_temp = t;
          g_temp_dec = td;
          g_dht11_ok = 1;
          g_dht11_valid = 1;
          g_env_dirty = 1;
          Uart_SendEnv();
        }
        else
        {
          g_dht11_ok = 0;
          g_env_dirty = 1;
          Uart_SendErr();
        }
        App_RefreshEnv();
        App_RefreshStatus();
      }
    }

    /* USER CODE BEGIN 3 */
  }
  /* USER CODE END 3 */
}

/* ========================================================================== */
/*                            USART 接收回调                                  */
/* ========================================================================== */
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    uint16_t next = (uint16_t)((rx_head + 1U) % RX_QUEUE_SIZE);
    if (next != rx_tail)
    {
      rx_queue[rx_head] = rx_byte;
      rx_head = next;
    }
    HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
  }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    tx_tail = (uint16_t)((tx_tail + 1U) % TX_QUEUE_SIZE);
    tx_busy = 0;
    Uart_KickTx();
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
  if (huart->Instance == USART1)
  {
    /* 清除 ORE/FE/NE/PE，重新挂接收，避免连续字节把接收卡死 */
    __HAL_UART_CLEAR_OREFLAG(huart);
    huart->ErrorCode = HAL_UART_ERROR_NONE;
    (void)HAL_UART_Receive_IT(&huart1, &rx_byte, 1);
  }
}

/* ========================================================================== */
/*                            定时器回调                                     */
/* ========================================================================== */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* CubeMX uses TIM1 as the HAL millisecond timebase. Keep HAL_Delay,
     DHT scheduling, and UART timeout timing alive alongside the app timers. */
  if (htim->Instance == TIM1)
  {
    HAL_IncTick();
  }
  else if (htim->Instance == TIM6)
  {
    /* 软件时钟：只走时分秒；日期不自动跨日（无 RTC） */
    if (++g_sec >= 60U)
    {
      g_sec = 0;
      if (++g_min >= 60U)
      {
        g_min = 0;
        if (++g_hour >= 24U)
        {
          g_hour = 0;
        }
      }
    }
    g_time_changed = 1;
  }
  else if (htim->Instance == TIM7)
  {
    Seg_Scan();
  }
}

/* ========================================================================== */
/*                            按键回调                                       */
/* ========================================================================== */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin)
{
  static uint32_t last_tick[3] = {0, 0, 0};
  uint32_t now = HAL_GetTick();
  uint8_t idx;

  if (GPIO_Pin == GPIO_PIN_0)      idx = 0;
  else if (GPIO_Pin == GPIO_PIN_1) idx = 1;
  else if (GPIO_Pin == GPIO_PIN_2) idx = 2;
  else return;

  if (now - last_tick[idx] < KEY_DEBOUNCE_MS) return;

  /* 低有效，确认按键仍按下 */
  if (HAL_GPIO_ReadPin(GPIOE, GPIO_Pin) != GPIO_PIN_RESET) return;
  last_tick[idx] = now;

  if (GPIO_Pin == GPIO_PIN_0)      g_hour = (uint8_t)((g_hour + 1U) % 24U);
  else if (GPIO_Pin == GPIO_PIN_1) g_min  = (uint8_t)((g_min + 1U) % 60U);
  else                             g_sec  = (uint8_t)((g_sec + 1U) % 60U);

  g_time_changed = 1;
  g_date_dirty = 1;
}

/* ========================================================================== */
/*                            DWT 微秒延时                                   */
/* ========================================================================== */
static void DWT_Init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static void DWT_Delay_us(uint32_t us)
{
  uint32_t start = DWT->CYCCNT;
  uint32_t ticks = us * (SystemCoreClock / 1000000U);
  while ((DWT->CYCCNT - start) < ticks)
  {
  }
}

/* ========================================================================== */
/*                               DHT11                                       */
/* ========================================================================== */
static uint8_t DHT11_WaitLevel(uint8_t level, uint16_t timeout_us)
{
  uint16_t t = 0;
  while (DHT11_READ() != level)
  {
    if (++t > timeout_us) return 0;
    DWT_Delay_us(1);
  }
  return 1;
}

static uint8_t DHT11_Read(uint8_t *humi, uint8_t *humi_dec,
                          uint8_t *temp, uint8_t *temp_dec)
{
  uint8_t data[5] = {0};
  uint8_t i, j;

  /* 主机起始：拉低 >=18 ms，再释放 */
  DHT11_LOW();
  DWT_Delay_us(18000);
  DHT11_HIGH();
  DWT_Delay_us(30);

  /* 响应：低 80 us -> 高 80 us -> 低 80 us */
  if (!DHT11_WaitLevel(0, 120)) return 0;
  if (!DHT11_WaitLevel(1, 120)) return 0;
  if (!DHT11_WaitLevel(0, 120)) return 0;

  /* 40 bit：50 us 低 + 26~28 us(0) / 70 us(1) 高 */
  for (i = 0; i < 5U; i++)
  {
    for (j = 0; j < 8U; j++)
    {
      if (!DHT11_WaitLevel(1, 90)) return 0;
      DWT_Delay_us(35);
      data[i] <<= 1;
      if (DHT11_READ()) data[i] |= 1U;
      if (!DHT11_WaitLevel(0, 120)) return 0;
    }
  }

  if ((uint8_t)(data[0] + data[1] + data[2] + data[3]) != data[4])
    return 0;

  *humi = data[0];
  *humi_dec = data[1];
  *temp = data[2] & 0x7FU;
  *temp_dec = data[3];
  return 1;
}

/* ========================================================================== */
/*                           串口协议                                       */
/* ========================================================================== */
static void Uart_Send(const char *s)
{
  while (*s != '\0')
  {
    uint16_t next = (uint16_t)((tx_head + 1U) % TX_QUEUE_SIZE);
    if (next == tx_tail) break;          /* 队列满则丢弃，不能死等 */
    tx_queue[tx_head] = (uint8_t)*s++;
    tx_head = next;
  }
  Uart_KickTx();
}

static void Uart_KickTx(void)
{
  if (!tx_busy && tx_tail != tx_head)
  {
    tx_busy = 1;
    if (HAL_UART_Transmit_IT(&huart1, &tx_queue[tx_tail], 1) != HAL_OK)
    {
      tx_busy = 0;
    }
  }
}

static void Uart_SendAck(void)
{
  char buf[24];
  ack_cnt++;
  (void)snprintf(buf, sizeof(buf), "ACK,%u\r\n", (unsigned)ack_cnt);
  Uart_Send(buf);
}

static void Uart_SendEnv(void)
{
  char buf[64];
  (void)snprintf(buf, sizeof(buf), "ENV,%u,%u.%u,%u.%u,OK\r\n",
                 (unsigned)g_env_seq,
                 (unsigned)g_temp, (unsigned)g_temp_dec,
                 (unsigned)g_humi, (unsigned)g_humi_dec);
  Uart_Send(buf);
  g_env_seq++;
}

static void Uart_SendErr(void)
{
  Uart_Send("ERR,DHT11,3\r\n");
}

static void Uart_SendTime(uint8_t ok)
{
  Uart_Send(ok ? "TIME,OK\r\n" : "TIME,INVALID\r\n");
}

static uint8_t Packet_IsAllFF(const uint8_t *p)
{
  uint8_t i;
  for (i = 0; i < PKT_LEN; i++)
  {
    if (p[i] != 0xFFU) return 0;
  }
  return 1;
}

static const uint8_t MONTH_DAYS[12] = {31,28,31,30,31,30,31,31,30,31,30,31};

static uint8_t Packet_Validate(const uint8_t *p)
{
  uint8_t max_day;

  if (p[0] > 99U) return 0;
  if (p[1] < 1U || p[1] > 12U) return 0;

  max_day = MONTH_DAYS[p[1] - 1U];
  if (p[1] == 2U && (p[0] % 4U) == 0U) max_day = 29U;
  if (p[2] < 1U || p[2] > max_day) return 0;

  if (p[3] < 1U || p[3] > 7U) return 0;
  if (p[4] > 23U) return 0;
  if (p[5] > 59U) return 0;
  if (p[6] > 59U) return 0;
  return 1;
}

static void Packet_Commit(const uint8_t *p)
{
  g_year  = p[0];
  g_month = p[1];
  g_day   = p[2];
  g_week  = p[3];
  g_hour  = p[4];
  g_min   = p[5];
  g_sec   = p[6];

  g_time_changed = 1;
  g_date_dirty = 1;
}

static void Uart_ProcessQueue(void)
{
  while (rx_tail != rx_head)
  {
    uint8_t b = rx_queue[rx_tail];
    rx_tail = (uint16_t)((rx_tail + 1U) % RX_QUEUE_SIZE);

    Uart_SendAck();

    packet[pkt_pos++] = b;
    if (pkt_pos >= PKT_LEN)
    {
      pkt_pos = 0;

      /* 0xFF 探测包：必须返回 INVALID，且不能改写日期 */
      if (Packet_IsAllFF(packet))
      {
        Uart_SendTime(0);
      }
      else if (Packet_Validate(packet))
      {
        Packet_Commit(packet);
        Uart_SendTime(1);
      }
      else
      {
        Uart_SendTime(0);
      }
    }
  }
}

/* ========================================================================== */
/*                               LCD 驱动                                    */
/* ========================================================================== */
static void LCD_WriteCmd(uint8_t cmd)
{
  LCD_CMD_ADDR = cmd;
}

static void LCD_WriteData(uint8_t data)
{
  LCD_DATA_ADDR = data;
}

static void LCD_WritePixel(uint16_t color)
{
  /* The FSMC and LCD are configured for a 16-bit RGB565 data bus. */
  LCD_DATA_ADDR = color;
}

static void LCD_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
  LCD_WriteCmd(0x2A);
  LCD_WriteData((uint8_t)(x0 >> 8)); LCD_WriteData((uint8_t)x0);
  LCD_WriteData((uint8_t)(x1 >> 8)); LCD_WriteData((uint8_t)x1);

  LCD_WriteCmd(0x2B);
  LCD_WriteData((uint8_t)(y0 >> 8)); LCD_WriteData((uint8_t)y0);
  LCD_WriteData((uint8_t)(y1 >> 8)); LCD_WriteData((uint8_t)y1);

  LCD_WriteCmd(0x2C);
}

static void LCD_FillRect(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color)
{
  uint32_t n;

  if (x0 >= LCD_W || y0 >= LCD_H) return;
  if (x1 >= LCD_W) x1 = LCD_W - 1U;
  if (y1 >= LCD_H) y1 = LCD_H - 1U;
  if (x1 < x0 || y1 < y0) return;

  LCD_SetWindow(x0, y0, x1, y1);
  n = (uint32_t)(x1 - x0 + 1U) * (uint32_t)(y1 - y0 + 1U);
  while (n--)
  {
    LCD_WritePixel(color);
  }
}

static void LCD_Init(void)
{
  HAL_Delay(150);          /* 等待 LCD 电源/复位稳定 */

  /* 软件复位 */
  LCD_WriteCmd(0x01);
  HAL_Delay(120);

  LCD_WriteCmd(0xCF); LCD_WriteData(0x00); LCD_WriteData(0xC1); LCD_WriteData(0x30);
  LCD_WriteCmd(0xED); LCD_WriteData(0x64); LCD_WriteData(0x03); LCD_WriteData(0x12); LCD_WriteData(0x81);
  LCD_WriteCmd(0xE8); LCD_WriteData(0x85); LCD_WriteData(0x00); LCD_WriteData(0x78);
  LCD_WriteCmd(0xCB); LCD_WriteData(0x39); LCD_WriteData(0x2C); LCD_WriteData(0x00); LCD_WriteData(0x34); LCD_WriteData(0x02);
  LCD_WriteCmd(0xF7); LCD_WriteData(0x20);
  LCD_WriteCmd(0xEA); LCD_WriteData(0x00); LCD_WriteData(0x00);
  LCD_WriteCmd(0xC0); LCD_WriteData(0x23);
  LCD_WriteCmd(0xC1); LCD_WriteData(0x10);
  LCD_WriteCmd(0xC5); LCD_WriteData(0x3E); LCD_WriteData(0x28);
  LCD_WriteCmd(0xC7); LCD_WriteData(0x86);
  LCD_WriteCmd(0x36); LCD_WriteData(0x28);  /* 横屏 320x240 */
  LCD_WriteCmd(0x37); LCD_WriteData(0x00);
  LCD_WriteCmd(0x3A); LCD_WriteData(0x55);
  LCD_WriteCmd(0xB1); LCD_WriteData(0x00); LCD_WriteData(0x18);
  LCD_WriteCmd(0xB6); LCD_WriteData(0x08); LCD_WriteData(0x82); LCD_WriteData(0x27);
  LCD_WriteCmd(0xF2); LCD_WriteData(0x00);
  LCD_WriteCmd(0x26); LCD_WriteData(0x01);
  LCD_WriteCmd(0xE0); LCD_WriteData(0x0F); LCD_WriteData(0x31); LCD_WriteData(0x2B); LCD_WriteData(0x0C);
  LCD_WriteData(0x0E); LCD_WriteData(0x08); LCD_WriteData(0x4E); LCD_WriteData(0xF1);
  LCD_WriteData(0x37); LCD_WriteData(0x07); LCD_WriteData(0x10); LCD_WriteData(0x03);
  LCD_WriteData(0x0E); LCD_WriteData(0x09); LCD_WriteData(0x00);
  LCD_WriteCmd(0xE1); LCD_WriteData(0x00); LCD_WriteData(0x0E); LCD_WriteData(0x14); LCD_WriteData(0x03);
  LCD_WriteData(0x11); LCD_WriteData(0x07); LCD_WriteData(0x31); LCD_WriteData(0xC1);
  LCD_WriteData(0x48); LCD_WriteData(0x08); LCD_WriteData(0x0F); LCD_WriteData(0x0C);
  LCD_WriteData(0x31); LCD_WriteData(0x36); LCD_WriteData(0x0F);

  LCD_WriteCmd(0x11);
  HAL_Delay(120);
  LCD_WriteCmd(0x29);
  HAL_Delay(20);

  LCD_FillRect(0, 0, LCD_W - 1U, LCD_H - 1U, COL_BG);
}

/* 5x7 字模，列优先，bit0 在最上面。只覆盖 0-9、A-Z 和常用符号。 */
static const uint8_t FONT5X7[59][5] = {
  [0]  = {0x00,0x00,0x00,0x00,0x00}, /* space */
  [5]  = {0x23,0x13,0x08,0x64,0x62}, /* % */
  [11] = {0x08,0x08,0x3E,0x08,0x08}, /* + */
  [13] = {0x08,0x08,0x08,0x08,0x08}, /* - */
  [14] = {0x00,0x60,0x60,0x00,0x00}, /* . */
  [15] = {0x20,0x10,0x08,0x04,0x02}, /* / */
  [16] = {0x3E,0x51,0x49,0x45,0x3E}, /* 0 */
  [17] = {0x00,0x42,0x7F,0x40,0x00}, /* 1 */
  [18] = {0x42,0x61,0x51,0x49,0x46}, /* 2 */
  [19] = {0x21,0x41,0x45,0x4B,0x31}, /* 3 */
  [20] = {0x18,0x14,0x12,0x7F,0x10}, /* 4 */
  [21] = {0x27,0x45,0x45,0x45,0x39}, /* 5 */
  [22] = {0x3C,0x4A,0x49,0x49,0x30}, /* 6 */
  [23] = {0x01,0x71,0x09,0x05,0x03}, /* 7 */
  [24] = {0x36,0x49,0x49,0x49,0x36}, /* 8 */
  [25] = {0x06,0x49,0x49,0x29,0x1E}, /* 9 */
  [26] = {0x00,0x36,0x36,0x00,0x00}, /* : */
  [33] = {0x7E,0x11,0x11,0x11,0x7E}, /* A */
  [34] = {0x7F,0x49,0x49,0x49,0x36}, /* B */
  [35] = {0x3E,0x41,0x41,0x41,0x22}, /* C */
  [36] = {0x7F,0x41,0x41,0x22,0x1C}, /* D */
  [37] = {0x7F,0x49,0x49,0x49,0x41}, /* E */
  [38] = {0x7F,0x09,0x09,0x09,0x01}, /* F */
  [39] = {0x3E,0x41,0x49,0x49,0x7A}, /* G */
  [40] = {0x7F,0x08,0x08,0x08,0x7F}, /* H */
  [41] = {0x00,0x41,0x7F,0x41,0x00}, /* I */
  [42] = {0x20,0x40,0x41,0x3F,0x01}, /* J */
  [43] = {0x7F,0x08,0x14,0x22,0x41}, /* K */
  [44] = {0x7F,0x40,0x40,0x40,0x40}, /* L */
  [45] = {0x7F,0x02,0x0C,0x02,0x7F}, /* M */
  [46] = {0x7F,0x04,0x08,0x10,0x7F}, /* N */
  [47] = {0x3E,0x41,0x41,0x41,0x3E}, /* O */
  [48] = {0x7F,0x09,0x09,0x09,0x06}, /* P */
  [49] = {0x3E,0x41,0x51,0x21,0x5E}, /* Q */
  [50] = {0x7F,0x09,0x19,0x29,0x46}, /* R */
  [51] = {0x46,0x49,0x49,0x49,0x31}, /* S */
  [52] = {0x01,0x01,0x7F,0x01,0x01}, /* T */
  [53] = {0x3F,0x40,0x40,0x40,0x3F}, /* U */
  [54] = {0x1F,0x20,0x40,0x20,0x1F}, /* V */
  [55] = {0x3F,0x40,0x38,0x40,0x3F}, /* W */
  [56] = {0x63,0x14,0x08,0x14,0x63}, /* X */
  [57] = {0x07,0x08,0x70,0x08,0x07}, /* Y */
  [58] = {0x61,0x51,0x49,0x45,0x43}  /* Z */
};

static void LCD_DrawChar(uint16_t x, uint16_t y, char ch, uint8_t scale,
                         uint16_t fg, uint16_t bg)
{
  const uint8_t *f;
  uint16_t px, py, sx, sy;
  uint16_t w = (uint16_t)(6U * scale);
  uint16_t h = (uint16_t)(7U * scale);

  if (ch < 32 || ch > 90) ch = ' ';
  f = FONT5X7[(uint8_t)ch - 32U];

  LCD_SetWindow(x, y, (uint16_t)(x + w - 1U), (uint16_t)(y + h - 1U));

  for (py = 0; py < h; py++)
  {
    sy = (uint16_t)(py / scale);
    for (px = 0; px < w; px++)
    {
      uint8_t on = 0;
      sx = (uint16_t)(px / scale);
      if (sx < 5U && sy < 7U)
      {
        on = (uint8_t)((f[sx] >> sy) & 0x01U);
      }
      {
        uint16_t c = on ? fg : bg;
        LCD_WritePixel(c);
      }
    }
  }
}

static void LCD_DrawString(uint16_t x, uint16_t y, const char *s, uint8_t scale,
                           uint16_t fg, uint16_t bg)
{
  while (*s)
  {
    LCD_DrawChar(x, y, *s, scale, fg, bg);
    x = (uint16_t)(x + 6U * scale);
    s++;
  }
}

static void LCD_DrawStringCentered(uint16_t y, const char *s, uint8_t scale,
                                   uint16_t fg, uint16_t bg)
{
  uint16_t w = (uint16_t)(strlen(s) * 6U * scale);
  uint16_t x = (w < LCD_W) ? (uint16_t)((LCD_W - w) / 2U) : 0U;
  LCD_DrawString(x, y, s, scale, fg, bg);
}

/* ========================================================================== */
/*                               界面                                       */
/* ========================================================================== */
static void App_DrawStatic(void)
{
  LCD_FillRect(0, 0, LCD_W - 1U, LCD_H - 1U, COL_BG);
  LCD_FillRect(0, 0, LCD_W - 1U, 23U, COL_PANEL);
  LCD_DrawString(8, 4, "ENV / STATION", 2, COL_CYAN, COL_PANEL);
  LCD_DrawString(268, 4, "V1.0", 2, COL_GRAY, COL_PANEL);

  LCD_FillRect(0, 29, LCD_W - 1U, 30U, COL_CYAN);
  LCD_FillRect(0, 90, LCD_W - 1U, 90U, COL_GRAY);
  LCD_FillRect(0, 155, LCD_W - 1U, 155U, COL_GRAY);

  LCD_DrawString(12, 96, "TEMP", 2, COL_GRAY, COL_BG);
  LCD_DrawString(12, 126, "HUMI", 2, COL_GRAY, COL_BG);
  LCD_DrawString(12, 160, "STATUS", 2, COL_GRAY, COL_BG);
}

static void App_RefreshTime(void)
{
  char buf[16];
  (void)snprintf(buf, sizeof(buf), "%02u:%02u:%02u",
                 (unsigned)g_hour, (unsigned)g_min, (unsigned)g_sec);
  LCD_DrawStringCentered(36, buf, 5, COL_WHITE, COL_BG);
}

static void App_RefreshDate(void)
{
  char buf[32];
  uint8_t w = (g_week >= 1U && g_week <= 7U) ? (uint8_t)(g_week - 1U) : 0U;
  (void)snprintf(buf, sizeof(buf), "%04u-%02u-%02u  %s",
                 (unsigned)(2000U + g_year), (unsigned)g_month, (unsigned)g_day,
                 WEEK_NAME[w]);
  LCD_DrawStringCentered(72, buf, 2, COL_CYAN, COL_BG);
}

static void App_RefreshEnv(void)
{
  char buf[32];

  if (g_dht11_valid)
  {
    (void)snprintf(buf, sizeof(buf), "%2u.%u C", (unsigned)g_temp, (unsigned)g_temp_dec);
    LCD_DrawString(80, 96, buf, 3, COL_YELLOW, COL_BG);

    (void)snprintf(buf, sizeof(buf), "%2u.%u %%RH", (unsigned)g_humi, (unsigned)g_humi_dec);
    LCD_DrawString(80, 126, buf, 3, COL_CYAN, COL_BG);
  }
  else
  {
    LCD_DrawString(80, 96, "--.- C", 3, COL_GRAY, COL_BG);
    LCD_DrawString(80, 126, "--.- %RH", 3, COL_GRAY, COL_BG);
  }
}

static void App_RefreshStatus(void)
{
  char buf[24];

  LCD_DrawString(80, 160, g_dht11_ok ? "DHT11 OK" : "DHT11 ERR",
                 2, g_dht11_ok ? COL_GREEN : COL_RED, COL_BG);
  LCD_DrawString(210, 160, "115200", 2, COL_WHITE, COL_BG);

  (void)snprintf(buf, sizeof(buf), "SEQ %u", (unsigned)g_env_seq);
  LCD_DrawString(8, 182, buf, 1, COL_GRAY, COL_BG);
  LCD_DrawString(8, 205, "PC13 DHT11  FSMC LCD/SEG  USART1", 1, COL_GRAY, COL_BG);
}

/* ========================================================================== */
/*                              数码管                                       */
/* ========================================================================== */
static uint8_t seg_code_for_digit(uint8_t d)
{
  /* 共阳数码管：段码位为 0 点亮；a=bit0 ... dp=bit7 */
  static const uint8_t code[10] = {
    0xC0, 0xF9, 0xA4, 0xB0, 0x99, 0x92, 0x82, 0xF8, 0x80, 0x90
  };
  return (d <= 9U) ? code[d] : 0xFFU;
}

static void Seg_Update(void)
{
  seg_code[0] = seg_code_for_digit((uint8_t)(g_hour / 10U));
  seg_code[1] = seg_code_for_digit((uint8_t)(g_hour % 10U));
  seg_code[2] = seg_code_for_digit((uint8_t)(g_min / 10U));
  seg_code[3] = seg_code_for_digit((uint8_t)(g_min % 10U));
  seg_code[4] = seg_code_for_digit((uint8_t)(g_sec / 10U));
  seg_code[5] = seg_code_for_digit((uint8_t)(g_sec % 10U));
}

static void Seg_Scan(void)
{
  /* 位选低有效：DS_Bit1..6 对应 bit0..bit5 */
  static const uint8_t digit_sel[6] = {0xFE, 0xFD, 0xFB, 0xF7, 0xEF, 0xDF};
  uint16_t word = ((uint16_t)digit_sel[seg_idx] << 8) | seg_code[seg_idx];

  SEG_LATCH_ADDR = word;
  seg_idx++;
  if (seg_idx >= 6U) seg_idx = 0;
}

/* ========================================================================== */
/*                           外设初始化                                      */
/* ========================================================================== */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 336;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                              | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();
  __HAL_RCC_GPIOE_CLK_ENABLE();
  __HAL_RCC_GPIOF_CLK_ENABLE();
  __HAL_RCC_GPIOG_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();

  /* PC13 = DHT11，开漏输出，释放时由上拉拉高 */
  HAL_GPIO_WritePin(DHT11_PORT, DHT11_PIN, GPIO_PIN_SET);
  GPIO_InitStruct.Pin = DHT11_PIN;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_OD;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_HIGH;
  HAL_GPIO_Init(DHT11_PORT, &GPIO_InitStruct);

  /* PE0/PE1/PE2 按键，下降沿 + 上拉 */
  GPIO_InitStruct.Pin = GPIO_PIN_0 | GPIO_PIN_1 | GPIO_PIN_2;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOE, &GPIO_InitStruct);

  HAL_NVIC_SetPriority(EXTI0_IRQn, 6, 0);
  HAL_NVIC_SetPriority(EXTI1_IRQn, 6, 0);
  HAL_NVIC_SetPriority(EXTI2_IRQn, 6, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);
  HAL_NVIC_EnableIRQ(EXTI1_IRQn);
  HAL_NVIC_EnableIRQ(EXTI2_IRQn);
}

void Error_Handler(void)
{
  __disable_irq();
  while (1)
  {
  }
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
  (void)file;
  (void)line;
}
#endif
