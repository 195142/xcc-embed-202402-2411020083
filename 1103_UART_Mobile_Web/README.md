# 实验4：串口上报与手机网页监测

这是独立的 STM32CubeMX + STM32CubeIDE 工程，目标器件为星火 STM32F407ZET6。原工作区中的其他实验项目未修改。

## 板端资源

- CubeMX 工程：`1103_UART_Mobile_Web.ioc`
- 固件入口：`Core/Src/main.c`
- DHT11 使用板载数据线 PC13；测量失败上报 `ERR,DHT11,3`，并保留上一条有效温湿度。
- LCD 通过 FSMC NE4；数码管通过 FSMC NE3；TIM6 运行软件时钟，TIM7 扫描数码管。
- PE0、PE1、PE2 分别调整时、分、秒；软件时钟无 RTC，断电后不保存且不自动跨日。
- USART1：PA9/PA10，115200、8-N-1，通过开发板 USB 串口桥连接电脑。

每条有效测量发送 `ENV,<seq>,<温度>,<湿度>,OK\r\n`；传感器异常发送 `ERR,DHT11,3\r\n`。主机每字节应答采用文本 `ACK,<n>\r\n`。校时下行仍是 7 字节 `YY MM DD WEEK HH MM SS`，设备返回 `TIME,OK` 或 `TIME,INVALID`。

## 本机 CubeMX / CubeIDE

1. 在 STM32CubeMX 中打开本目录的 `1103_UART_Mobile_Web.ioc`，检查器件为 STM32F407ZET6、USART1 PA9/PA10、PC13、FSMC、TIM6/TIM7，保存工程。
2. 在 CubeIDE 中通过 **File → Import → Existing Projects into Workspace** 导入本目录，编译 `1103_UART_Mobile_Web`。下载调试使用现有板卡的 CMSIS-DAP/SWD 调试器。
3. 烧录后退出调试运行模式，保持板卡连接。不要同时打开串口助手和网页服务，因为一个 COM 口只能由一个程序独占。

## 电脑网页与手机访问

Windows 11 安装 Python 3.9 或更新版本后，在 `host` 子目录运行：

```powershell
py -m pip install -r requirements.txt
py server.py --list
py server.py --port COM5
```

把 `COM5` 换成 `--list` 显示的开发板 USB 串口号。服务监听 `0.0.0.0:8765`；电脑浏览器打开 `http://127.0.0.1:8765/`。手机和电脑连到同一热点后，手机访问电脑当前 Wi-Fi/热点 IPv4 地址，例如 `http://192.168.137.1:8765/`。若 Windows 防火墙询问，允许 Python 在当前专用网络通信。

网页每秒读取 `/api/data` 的缓存；不会因浏览器刷新而重复采样。串口连接状态与样本新鲜度分别显示；超过 7 秒无有效 ENV 样本会标记过期。DHT11 的 ERR 会保留最后有效读数与接收时间，历史缓存最多 180 条，进程重启后清空。

点击“同步电脑时间”后 `/api/sync` 只会返回排队状态（HTTP 202）。电脑串口线程先发 7 字节 `0xFF` 探测并等 `TIME,INVALID` 恢复设备分组边界，再发电脑本地日期时间；只有实际日期包收到 `TIME,OK` 才报告成功，整个事务最多等待 3 秒。

## 验证记录

- `py -m unittest test_server.py`：仅验证消息解析、缓存错误保持、序号回绕/复位和 ACK/TIME 区分，不模拟硬件数据。
- 真板验收必须现场记录 LCD/数码管、ENV、网页、TIME 确认、ERR/过期、USB 断开和恢复；没有实测的故障项应标记“未实测”。
