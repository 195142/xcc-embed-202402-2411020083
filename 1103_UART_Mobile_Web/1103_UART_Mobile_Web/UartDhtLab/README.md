# UartDhtLab（实验七固件）

STM32F407ZET6 + Keil MDK5 工程。在实验六基础上把“逐字节 ACK 校时”升级为：
周期上报 ENV/ERR 二进制帧 + 结构化 ACK/TIME 应答，供电脑网关转成手机网页。

## 打开与构建

- 工程：`MDK-ARM/UartDhtLab.uvprojx`（ARMCC V5，C99，MicroLIB，器件 STM32F407ZETx）
- 配置源：`UartDhtLab.ioc`（CubeMX，Toolchain 选 MDK-ARM V5）
- 输出：`UartDhtLab.hex`（工程根目录），下载地址 0x08000000
- 命令行构建：`bash ../build_armcc.sh`

当前镜像：Code 10204 B / RO 12468 B / RW 132 B / ZI 1580 B，0 Error 0 Warning。

## 运行现象

1. LCD 上半屏时钟每秒走，日期/星期来自软时钟；
2. 每 2.1 s 采一次 DHT11：成功更新温度/湿度并发 ENV（13 B），失败保留旧值并发 ERR（9 B）；
3. 串口 115200 8N1，十六进制可见 `A5 01 09 ...`；LCD 底部 `UART RX/TX/ACK` 计数递增；
4. 上位机发 `0xFF` 后设备回 `A5 03 09 01 ...`（INVALID），随后 300 ms 内收到 7 字节时间，
   合法则写时钟并回 `A5 03 09 00 ...`，LCD 的 `SYNC` 显示 OK；非法显示 NG。

## 分区改动（相对实验六）

| 文件 | 改动 |
| --- | --- |
| `Core/Inc/protocol.h`、`Core/Src/protocol.c` | 新增：帧常量、累加和、ENV/ERR/ACK 组帧、0xFF 探测 + 7 B 时间窗状态机、星期计算 |
| `Core/Inc/app_uart.h`、`Core/Src/app_uart.c` | 重写：USART1 环形队列、逐字节解析、成功/错误上报、ACK 与时钟结果回传 |
| `Core/Src/main.c` | 新增 `App_Report()`（用 successes/failures 判断新样本）、LCD 串口状态行、标题 |
| `MDK-ARM/UartDhtLab.uvprojx` | 加入 `protocol.c` |

其余 DHT11、软时钟、LCD、数码管、按键代码沿用实验六，未改动行为。
