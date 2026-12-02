# 实验七 串口上报与手机网页监测

开发板把 DHT11 温湿度与传感器错误以二进制帧经 USART1（板载 USB 串口桥，115200 8N1）上报；
电脑上的 `host/gateway.py` 把串口字节流变成 HTTP 服务，同一 Wi-Fi / 热点下的手机浏览器每秒读取缓存，
显示实时值、180 点趋势与数据时效，并可一键用电脑时间校准开发板。

本目录是完整交付：固件工程、上位机、网页、测试、报告、截图与打包脚本。已在真实硬件（COM3）上跑通
采集、上网页、校时与非法日期拒绝。

## 快速开始

```bat
:: 真机（板载 USB 串口桥在设备管理器里的端口号，本次是 COM3）
python host\gateway.py --port COM3 --http-port 8765

:: 没有开发板：模拟设备 + 网页（页面会显示“模拟”徽标）
python host\gateway.py --sim --http-port 8765
```

浏览器打开 `http://127.0.0.1:8765`；手机与电脑连同一网络后打开 `http://<电脑IP>:8765`
（本次为 `http://10.3.81.228:8765`）。

- 查看可用串口：`python host\gateway.py --list`
- 模拟故障：`--sim-profile faulty|dead|checksum|failing|silent|stops`
- 样例数据写入 `host/logs/samples.csv`（`--no-csv` 关闭）
- 端口约定：8765 是正式网页端口；8766/8767/8768 只是测试用的辅助实例（failing / stops / 不存在的 COM99）；
  8769 是验证“静态页能开但 API 不可用”的临时静态服务器，未用于交付。

## 目录

| 路径 | 内容 |
| --- | --- |
| `UartDhtLab/` | Keil 工程（CubeMX 生成 + 应用代码），`UartDhtLab.ioc` 可回 CubeMX |
| `UartDhtLab/Core/Src/protocol.c`、`Core/Inc/protocol.h` | 上行组帧、协议常量与合法性检查 |
| `UartDhtLab/Core/Src/app_uart.c` | USART1 环形队列、逐字节状态机、ACK/TIME 上报 |
| `UartDhtLab/Core/Src/softclock.c` | 软件时钟；上电初值取编译时刻 `__DATE__`/`__TIME__` |
| `UartWeb.sct` | armlink scatter 文件，保证向量表在 0x08000000 |
| `UartDhtLab.hex` / `.bin` / `.axf` | 已构建产物（Code 12428 B / RO 12968 B） |
| `host/gateway.py` | 上位机：串口线程 + 解析 + HTTP + 校时线程 + CSV |
| `host/device_sim.py` | 与固件同规则的模拟设备，供无板联调与故障注入 |
| `host/protocol.py` | 与固件一致的帧格式与校验，测试与网关共用 |
| `host/web/` | 手机网页（`index.html` / `style.css` / `app.js`） |
| `host/tests/` | 19 项协议与网关自动化测试 |
| `shots/` | 手机/桌面截图（真机、校时、异常、过期、未连接、网关不可用） |
| `figure/` | 报告用示意图（系统、帧格式、时序、状态判定） |
| `report_figs.py`、`build_report.py` | 生成示意图与实验报告 |
| `build_armcc.sh` | 不打开 Keil 也能复现的 ARMCC 命令行构建（scatter + MicroLIB） |
| `tools/` | pyocd 调试、串口取证、CDP 手机截图脚本 |

## 固件构建与烧录

1. 打开 `UartDhtLab/MDK-ARM/UartDhtLab.uvprojx`（Keil MDK5 + STM32F4xx DFP 2.14.0，ARMCC V5）。
2. F7 构建，`UartDhtLab.hex` 在工程根目录；下载到 0x08000000。
3. 命令行等价构建：`bash build_armcc.sh`。
4. 没有 ST-Link 时用板载 CMSIS-DAP + pyocd：

```bat
pyocd flash -t stm32f407ze UartDhtLab.hex
pyocd reset -t stm32f407ze
```

烧录后先用串口助手确认每 2.1 s 一帧 `A5 01 09 …`（13 字节）。若复位后立刻 Lockup，
先读 0x08000000 前 8 字节，确认第一个字是合法栈顶（本次为 `B0 06 00 20 9D 01 00 08`）。

时钟与引脚沿用实验 3–6：HSE 8 MHz、SYSCLK 168 MHz、TIM6 1 Hz 软时钟、TIM7 1 kHz 数码管扫描、
PC13 DHT11、FSMC LCD/数码管、PE0/PE1/PE2 调时、PA9/PA10 USART1。

## 协议速查

上行帧（小端多字节）：`A5 | TYPE | LEN | payload | SUM`，SUM 为前 `4+LEN` 字节累加和取低 8 位。

| 帧 | TYPE | LEN | 负载 | 总长 |
| --- | --- | --- | --- | --- |
| ENV 温湿度 | 0x01 | 9 | flags, T整, T小, H整, H小, seq×4 | 13 B |
| ERR 传感器错误 | 0x02 | 5 | code, seq×4 | 9 B |
| ACK 校时应答 | 0x03 | 9 | result, ack_seq×2, yy,mm,dd,hh,mi,ss | 13 B |

下行校时：上位机先发 `0xFF` 探测 → 设备回 `ACK(result=1 INVALID)` 并打开 300 ms 窗口 →
上位机发 7 字节 `yy mm dd hh mi ss XOR`（XOR 为前 6 字节异或再异或 0x5A）→
设备整帧校验后写时钟并回 `ACK(result=0 OK)`+设备时间；非法日期回 INVALID，窗超时回 TIMEOUT。

## 测试

```bat
python -m unittest discover -s host\tests -v
```

19 项全过：协议往返、噪声重同步、坏校验和、超长 LEN、时间帧合法/非法、星期对照；
网关 HTTP 快照、180 点上限、校时 202→ok、离线 503、异常保留旧值、7 s 过期。

## 证据与边界

- 真机完成 T1～T6 与 T10：ENV 帧、网页实时更新、手机访问、点按钮校时（往返 299 ms）、
  非法日期 2026-02-30 被 ACK INVALID 拒绝且时钟不变、停网关后页面明确提示不可用；
- T7、T8 用 `device_sim.py` 注入故障验证页面行为（截图与正文均标注“模拟注入”）；
- T9 拔插 USB 未实测，报告写“未实测”，不用模拟结果冒充；
- 软件时钟无 RTC：复位回到编译时刻（`__DATE__`/`__TIME__`），午夜不跨日，断电不保持；
- 七字节下行没有帧头，靠 0xFF 探测 + 300 ms 窗口约束边界；串口重连不自动扫描新端口号。

## 报告

配置与现场步骤见 [操作步骤.md](操作步骤.md)；下面只列报告本身。

报告 `《实验七 串口上报与手机网页监测 实验报告》.docx`，含目的、要求、原理、设计、关键代码、
六个排错过程、T1–T10 测试表、19 项自动化测试、功能边界、结论与三个附录。
