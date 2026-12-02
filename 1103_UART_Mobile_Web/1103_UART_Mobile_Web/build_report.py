# -*- coding: utf-8 -*-
"""生成《实验七 串口上报与手机网页监测 实验报告.docx》。

所有插图来自 lab7/figure（示意图）与 lab7/shots（网页截图）；
代码段直接从工程文件里截取，避免报告与源码不一致。
"""

import os
import re

from docx import Document
from docx.enum.section import WD_SECTION
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_BREAK
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

HERE = os.path.dirname(os.path.abspath(__file__))
FIG = os.path.join(HERE, "figure")
SHOT = os.path.join(HERE, "shots")
SRC = os.path.join(HERE, "UartDhtLab", "Core", "Src")
HOST = os.path.join(HERE, "host")

doc = Document()
sec = doc.sections[0]
sec.page_width = Cm(21.0)
sec.page_height = Cm(29.7)
sec.top_margin = Cm(2.54)
sec.bottom_margin = Cm(2.54)
sec.left_margin = Cm(2.8)
sec.right_margin = Cm(2.8)

style = doc.styles["Normal"]
style.font.name = "宋体"
style.font.size = Pt(12)
style.element.rPr.rFonts.set(qn("w:eastAsia"), "宋体")
style.paragraph_format.line_spacing = Pt(24)
style.paragraph_format.space_before = Pt(0)
style.paragraph_format.space_after = Pt(0)


def _fonts(run, size, bold=False, east="宋体", mono=False):
    run.font.size = Pt(size)
    run.bold = bold
    if mono:
        run.font.name = "Consolas"
        run._element.rPr.rFonts.set(qn("w:eastAsia"), "宋体")
    else:
        run.font.name = "Times New Roman"
        run._element.rPr.rFonts.set(qn("w:eastAsia"), east)
    return run


def p(text, indent=True, size=12, bold=False, align=None, before=0, after=0):
    par = doc.add_paragraph()
    pf = par.paragraph_format
    pf.first_line_indent = Pt(size * 2) if indent else Pt(0)
    pf.space_before = Pt(before)
    pf.space_after = Pt(after)
    pf.line_spacing = Pt(24)
    if align == "center":
        par.alignment = WD_ALIGN_PARAGRAPH.CENTER
        pf.first_line_indent = Pt(0)
    elif align == "right":
        par.alignment = WD_ALIGN_PARAGRAPH.RIGHT
        pf.first_line_indent = Pt(0)
    else:
        par.alignment = WD_ALIGN_PARAGRAPH.JUSTIFY
    _fonts(par.add_run(text), size, bold)
    return par


def h1(text):
    par = doc.add_paragraph()
    pf = par.paragraph_format
    pf.space_before = Pt(18)
    pf.space_after = Pt(10)
    pf.line_spacing = Pt(30)
    pf.first_line_indent = Pt(0)
    _fonts(par.add_run(text), 16, True, east="黑体")
    return par


def h2(text):
    par = doc.add_paragraph()
    pf = par.paragraph_format
    pf.space_before = Pt(12)
    pf.space_after = Pt(6)
    pf.line_spacing = Pt(26)
    pf.first_line_indent = Pt(0)
    _fonts(par.add_run(text), 14, True, east="黑体")
    return par


def h3(text):
    par = doc.add_paragraph()
    pf = par.paragraph_format
    pf.space_before = Pt(8)
    pf.space_after = Pt(4)
    pf.line_spacing = Pt(24)
    pf.first_line_indent = Pt(0)
    _fonts(par.add_run(text), 12, True, east="黑体")
    return par


def caption(text):
    par = doc.add_paragraph()
    par.alignment = WD_ALIGN_PARAGRAPH.CENTER
    pf = par.paragraph_format
    pf.space_before = Pt(4)
    pf.space_after = Pt(10)
    pf.first_line_indent = Pt(0)
    pf.line_spacing = Pt(18)
    _fonts(par.add_run(text), 10.5, False, east="宋体")


def figure(name, text, width=15.0):
    par = doc.add_paragraph()
    par.alignment = WD_ALIGN_PARAGRAPH.CENTER
    par.paragraph_format.space_before = Pt(8)
    par.paragraph_format.first_line_indent = Pt(0)
    par.add_run().add_picture(os.path.join(FIG, name), width=Cm(width))
    caption(text)


def shot(name, text, width=6.0):
    par = doc.add_paragraph()
    par.alignment = WD_ALIGN_PARAGRAPH.CENTER
    par.paragraph_format.space_before = Pt(8)
    par.paragraph_format.first_line_indent = Pt(0)
    par.add_run().add_picture(os.path.join(SHOT, name), width=Cm(width))
    caption(text)


def shade(cell, color="F2F2F2"):
    tcPr = cell._tc.get_or_add_tcPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), color)
    tcPr.append(shd)


W_AVAIL = 15.2  # 版心宽度 cm（A4 21 cm - 左右各 2.8 cm）


def table(headers, rows, widths, font_size=9.5, header_fill="E8EEF7"):
    scale = W_AVAIL / float(sum(widths))
    widths = [w * scale for w in widths]
    t = doc.add_table(rows=len(rows) + 1, cols=len(headers))
    t.style = "Table Grid"
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    t.autofit = False
    tblPr = t._tbl.tblPr
    layout = OxmlElement("w:tblLayout")
    layout.set(qn("w:type"), "fixed")
    tblPr.append(layout)
    tw = OxmlElement("w:tblW")
    tw.set(qn("w:type"), "pct")
    tw.set(qn("w:w"), "5000")
    tblPr.append(tw)
    for j, w in enumerate(widths):
        t.columns[j].width = Cm(w)
    trPr = t.rows[0]._tr.get_or_add_trPr()
    th = OxmlElement("w:tblHeader")
    th.set(qn("w:val"), "true")
    trPr.append(th)
    for j, (h, w) in enumerate(zip(headers, widths)):
        cell = t.cell(0, j)
        cell.width = Cm(w)
        shade(cell, header_fill)
        par = cell.paragraphs[0]
        par.alignment = WD_ALIGN_PARAGRAPH.CENTER
        par.paragraph_format.line_spacing = Pt(15)
        par.paragraph_format.space_before = Pt(2)
        par.paragraph_format.space_after = Pt(2)
        _fonts(par.add_run(h), font_size, True)
    for i, row in enumerate(rows, start=1):
        trPr = t.rows[i]._tr.get_or_add_trPr()
        cs = OxmlElement("w:cantSplit")
        cs.set(qn("w:val"), "true")
        trPr.append(cs)
        for j, val in enumerate(row):
            cell = t.cell(i, j)
            cell.width = Cm(widths[j])
            par = cell.paragraphs[0]
            par.paragraph_format.line_spacing = Pt(15)
            par.paragraph_format.space_before = Pt(2)
            par.paragraph_format.space_after = Pt(2)
            par.alignment = WD_ALIGN_PARAGRAPH.LEFT if j == len(row) - 1 else WD_ALIGN_PARAGRAPH.CENTER
            _fonts(par.add_run(str(val)), font_size)
    doc.add_paragraph().paragraph_format.line_spacing = Pt(6)
    return t


def code(text, caption_text, size=8.5):
    par = doc.add_paragraph()
    pf = par.paragraph_format
    pf.first_line_indent = Pt(0)
    pf.space_before = Pt(6)
    pf.space_after = Pt(4)
    pf.line_spacing = Pt(13)
    pPr = par._p.get_or_add_pPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:fill"), "F7F7F7")
    pPr.append(shd)
    lines = text.rstrip("\n").split("\n")
    for i, line in enumerate(lines):
        if i:
            par.add_run().add_break()
        _fonts(par.add_run(line.replace("\t", "    ")), size, mono=True)
    caption(caption_text)


def code_slice(path, start, end, max_lines=46):
    with open(path, encoding="utf-8") as fh:
        text = fh.read()
    i = text.index(start)
    j = text.index(end, i) if end else len(text)
    body = text[i:j].rstrip()
    lines = body.split("\n")
    if len(lines) > max_lines:
        body = "\n".join(lines[:max_lines] + ["    /* … 以下略 … */"])
    return body


def add_page_number():
    footer = doc.sections[0].footer
    par = footer.paragraphs[0]
    par.alignment = WD_ALIGN_PARAGRAPH.CENTER
    _fonts(par.add_run("第 "), 9)
    fld = OxmlElement("w:fldSimple")
    fld.set(qn("w:instr"), " PAGE ")
    run = OxmlElement("w:r")
    rPr = OxmlElement("w:rPr")
    sz = OxmlElement("w:sz")
    sz.set(qn("w:val"), "18")
    rPr.append(sz)
    run.append(rPr)
    text = OxmlElement("w:t")
    text.text = "1"
    run.append(text)
    fld.append(run)
    par._p.append(fld)
    _fonts(par.add_run(" 页"), 9)


# ================================================================ 封面
par = doc.add_paragraph()
par.alignment = WD_ALIGN_PARAGRAPH.CENTER
par.paragraph_format.space_before = Pt(60)
_fonts(par.add_run("嵌入式系统"), 22, True, east="黑体")

par = doc.add_paragraph()
par.alignment = WD_ALIGN_PARAGRAPH.CENTER
par.paragraph_format.space_before = Pt(6)
_fonts(par.add_run("实 验 报 告"), 30, True, east="黑体")

info = [("实验名称", "实验七  串口上报与手机网页监测"),
        ("学    院", "计算与智能学院"),
        ("年级专业", "24 电信 2 班"),
        ("学生姓名", "唐煜茗"),
        ("学    号", "2411020081"),
        ("完成时间", "2026 年 12 月 1 日")]
t = doc.add_table(rows=len(info), cols=2)
t.alignment = WD_TABLE_ALIGNMENT.CENTER
t.autofit = False
tblPr = t._tbl.tblPr
borders = OxmlElement("w:tblBorders")
for edge in ("top", "left", "bottom", "right", "insideH", "insideV"):
    e = OxmlElement("w:" + edge)
    e.set(qn("w:val"), "nil")
    borders.append(e)
tblPr.append(borders)
for i, (k, v) in enumerate(info):
    c0, c1 = t.cell(i, 0), t.cell(i, 1)
    c0.width = Cm(4.2)
    c1.width = Cm(11.0)
    for cell, txt in ((c0, k), (c1, v)):
        par = cell.paragraphs[0]
        par.alignment = WD_ALIGN_PARAGRAPH.CENTER
        par.paragraph_format.space_before = Pt(6)
        par.paragraph_format.space_after = Pt(6)
        _fonts(par.add_run(txt), 13)

doc.add_paragraph().add_run().add_break(WD_BREAK.PAGE)

# ================================================================ 一、实验目的
h1("一、实验目的")
p("实验六把串口校时和温湿度采集拼在了一起，但两端都停在“串口助手”里：电脑只能看到一串字节，"
  "人要靠肉眼判断哪一帧有效。本实验把链路再往前推一步——开发板仍然只做串口，电脑把字节流变成可缓存的 HTTP 服务，"
  "手机浏览器直接查看真实温湿度，并反过来点一下按钮给开发板校时。具体目的如下：")
p("（1）理解“设备只负责采集与上报、网关负责协议解析与缓存、浏览器只负责展示”的三层分工，"
  "明确为什么开发板不需要 Wi-Fi，也能让手机看到数据。")
p("（2）设计一套可自描述的上行帧：帧头、类型、长度、负载、累加和五部分，使上位机可以同时区分 ENV、ERR、ACK 三类消息，"
  "而不是像实验六那样把 7 个裸字节直接当时间。")
p("（3）实现下行校时的边界恢复：七字节时间帧没有帧头，必须先发一个 0xFF 探测字节，"
  "让设备清空组包状态并回到“等探测”的确定位置，再在 300 ms 时间窗内收齐七字节，整帧校验通过才写时钟。")
p("（4）掌握用 Python 标准库搭一个够用的并发网关：串口线程只负责收字节，解析线程只更新共享状态，"
  "HTTP 线程只读快照，校时线程串行执行“探测→发时间→等 ACK”，四者用锁和队列解耦。")
p("（5）掌握“缓存优先”的网页数据口径：页面每秒取一次缓存，不因为刷新页面而重开串口或重新采样；"
  "传感器失败保留旧值并标错，超过 7 s 无有效样本标过期，串口断开显示未连接，不能用“上次正常”掩盖故障。")
p("（6）学会给嵌入式协议写测试：协议层用纯函数单测覆盖拆包、噪声、校验和、非法日期；"
  "网关层用模拟设备跑完整的 HTTP 与校时闭环，最后再到真机上复核。")

# ================================================================ 二、实验要求
h1("二、实验要求")
p("本实验在实验六工程的基础上完成，保留 LCD 日期时间、DHT11 采集、TIM6 软件计时、TIM7 数码管扫描、按键调时等基线功能，"
  "新增内容如下：")
p("（1）链路：USART1 经板载 USB 串口桥把数据送到电脑，115200 bit/s、8 数据位、无校验、1 停止位；"
  "电脑做 HTTP 服务，手机与电脑处于同一局域网或手机热点，开发板不直接联网。")
p("（2）上报：每次有效采样发一条完整的 ENV 消息，失败发一条 ERR 消息；上位机必须完整解析，"
  "不能沿用实验六“每收一字节回一个计数”的二进制 ACK 读法。")
p("（3）缓存：上位机保存最新有效样本及其接收时间；网页每秒请求一次缓存，不得在每次访问时重开设备或重新采样；"
  "历史最多保留 180 个样本，重启不保留。")
p("（4）状态：传感器失败时保留上一次读数与时间并标错；超过 7 s 没有有效样本标记过期；串口断开不得显示“正常”。")
p("（5）校时：手机点击按钮，上位机用电脑本地日期时间下发；开发板做合法性检查后确认；"
  "HTTP 202 只表示“已排队”，页面必须等设备 ACK 后才能显示成功。")
p("（6）验收：完成 T1～T10 十项测试，记录输入、预期、实际、证据与结论；"
  "软件模拟与真实硬件结果必须分别标注，不能互相替代。")

# ================================================================ 三、实验原理
h1("三、实验原理")
h2("3.1 系统总体结构")
p("系统由四部分组成：DHT11 单总线传感器、STM32F407 开发板、电脑上的 Python 网关、手机浏览器，如图 1 所示。"
  "开发板只做两件事——周期采集并显示、把结果按协议从 USART1 发出去；"
  "电脑上的 gateway.py 把串口字节流解析成结构化样本，维护“最新值 + 180 点历史 + 状态”，"
  "再用 8765 端口提供静态页面和 JSON 接口；手机只发 GET 取数据、发 POST 请求校时。")
figure("fig_system.png", "图 1  系统总体结构：串口是设备侧唯一的对外通道，HTTP 由电脑承担")

h2("3.2 上行协议")
p("上行帧统一为“A5 + 类型 + 负载长度 + 负载 + 累加和”。A5 是帧头，类型 0x01 表示 ENV、0x02 表示 ERR、0x03 表示 ACK；"
  "LEN 是负载字节数，整帧长度等于 4 + LEN；SUM 是帧头起前 4 + LEN 个字节的累加和取低 8 位。"
  "解析器先找 A5，再读 LEN：LEN 超过 12 就认为这个 A5 是数据里的巧合，丢弃后继续找下一个 A5，"
  "因此不会因为一次噪声把后续帧全部带偏。帧格式见图 2，字段含义见表 1。")
figure("fig_frame.png", "图 2  上行 ENV/ERR/ACK 与下行探测、七字节时间帧的字节布局")
p("多字节字段一律低字节在前：ENV 的序号是 4 字节小端，ACK 的 ack_seq 是 2 字节小端；温度、湿度各用一个整数字节加一个小数字节，"
  "例如 23.4 ℃ 编码为温度整数 23、温度小数 4。选这种“定长、无转义”的编码，是为了在 115200 下每帧只有十几字节，"
  "中断服务程序不必做任何拼接。")
table(["帧", "字节数", "字段与含义"],
      [["ENV", "13", "A5 01 09 flags T_int T_frac H_int H_frac seq0..seq3 SUM；flags bit0=1 表示本帧有效"],
       ["ERR", "9", "A5 02 05 code seq0..seq3 SUM；code 0=超时、1=脉宽异常、2=校验和错"],
       ["ACK", "13", "A5 03 09 result ack_seq0..1 yy mm dd hh mi ss SUM；result 0=OK、1=INVALID、2=CHECKSUM、3=TIMEOUT"],
       ["探测", "1", "FF，仅用于让设备回到确定的组包边界"],
       ["时间", "7", "yy mm dd hh mi ss XOR^5A，没有帧头，必须紧跟探测之后 300 ms 内到达"]],
      [1.8, 1.6, 12.0])

h2("3.3 下行校时与边界恢复")
p("七字节时间帧没有帧头，如果电脑在设备刚收到半个旧帧时突然发时间，设备无法判断哪一字节是年份。"
  "因此校时分两步：电脑先发 0xFF，设备收到后清空 s_time_len、进入“收七字节”状态并回一帧 ACK(INVALID)，"
  "表示“我这边已经对齐，你可以发了”；电脑收到应答后立即发七字节时间，设备在 300 ms 窗口内收齐，"
  "校验 XOR 字节与日期字段，全部合法才调用 SoftClock_SetDateTime，并回 ACK(OK) 与写入后的设备时间；"
  "任一字段非法则整帧丢弃、时钟保持原值，回 ACK(INVALID)。时序如图 3。")
figure("fig_seq.png", "图 3  周期采集、网页轮询与一键校时：校时必须先探测再发时间")
p("设备侧还有两个细节。其一，窗口内重复收到 0xFF 只重置计时，不把它当数据，避免电脑连点按钮把 0xFF 混进年份字节。"
  "其二，窗口超时会主动回一帧 ACK(TIMEOUT)，这样上位机不会一直挂在“等应答”上，失败原因也能落到页面上。")

h2("3.4 电脑网关")
p("gateway.py 用标准库 http.server、threading、queue、csv 实现，不依赖 Flask。四个执行体分工如下：")
p("· 串口线程：pyserial 打开端口，read(0.2 s) 把收到的字节喂给 FrameParser；读失败就关闭端口、置 online=False，每 3 s 重试打开。"
  "模拟模式（--sim）用 device_sim.py 代替真实串口，协议与固件逐字节一致，用于没有开发板时联调。", indent=False)
p("· 主线程 / HTTP 线程：ThreadingHTTPServer 每来一个请求就复制一份快照（加锁），把最新样本、180 点历史、"
  "传感器状态、设备在线状态、校时结果序列化后返回；写操作只有 POST /api/sync 一个。", indent=False)
p("· 校时线程：sync_jobs 队列串行取任务，发 0xFF、等 ACK、发七字节、等 ACK，整个过程最多约 2.4 s，"
  "不会阻塞 HTTP 线程；页面通过轮询 sync.state 从 pending 变成 ok/fail。", indent=False)
p("· CSV：每个 ENV 追加一行 time,seq,temperature,humidity，方便课后用 Excel 复核；网关重启会重新建文件并写表头。", indent=False)
table(["接口", "方法", "返回", "说明"],
      [["/api/data", "GET", "200 JSON", "最新样本、历史、传感器状态、设备状态、校时状态、统计计数"],
       ["/api/health", "GET", "200 JSON", "只返回 ok 与 online，便于脚本探活"],
       ["/api/sync", "POST", "202 / 503", "202 表示已排队，不代表成功；503 表示设备未连接，请求未受理"],
       ["/static/*", "GET", "200", "index.html、style.css、app.js 三个静态文件"]],
      [2.8, 1.4, 2.4, 8.8])

h2("3.5 网页的数据口径")
p("页面每秒 GET 一次 /api/data，拿到快照后只做渲染，不在浏览器里累计状态。传感器状态由网关判定，"
  "顺序是：串口不在线→未连接；在线但最近一帧是 ERR→传感器异常；否则看最新有效样本的时间戳，超过 7 s→数据过期；"
  "都不满足才是采集正常，如图 4。")
figure("fig_state.png", "图 4  网页“传感器状态”的判定顺序")
p("这样设计的原因是把“是否可信”的判断收在一个地方。页面不猜、不补、不沿用上次的成功；"
  "换一个前端（比如桌面浏览器或另一个手机）看到的结论也一致。历史曲线只画 ENV 样本，ERR 只改变状态与时效，"
  "不往曲线里塞 0 或上一次的值，避免把故障画成数据。")

h2("3.6 时间参数")
table(["参数", "取值", "位置", "理由"],
      [["采样周期", "2.1 s", "dht11.h DHT_PERIOD_MS", "满足 DHT11 上电与两次读取间隔要求"],
       ["数据过期", "7 s", "gateway.py STALE_MS", "约 3 个采样周期没来就认为不可信"],
       ["历史长度", "180 点", "gateway.py HISTORY_MAX", "约 6 分钟，够看趋势又不撑爆页面"],
       ["页面轮询", "1 s", "app.js setInterval", "与参考效果一致，刷新不重开串口"],
       ["校时窗口", "300 ms", "protocol.h PROTO_TIME_WINDOW_MS", "七字节 @115200 约 0.6 ms，留足调度余量"],
       ["ACK 超时", "1.2 s", "gateway.py SYNC_TIMEOUT", "两次 ACK 各等一次，失败可重试"],
       ["HTTP 端口", "8765", "gateway.py --http-port", "与课程参考效果一致"],
       ["上电默认时间", "编译时刻", "softclock.c __DATE__/__TIME__", "烧录即今天，复位不回到写死的旧日期"]],
      [2.6, 2.6, 6.4, 8.0])

# ================================================================ 四、系统设计
h1("四、系统设计")

h2("4.1 硬件连接")
p("实验板为 STM32F407ZET6 核心板，板载 CMSIS-DAP 调试器与 USB 串口桥（电脑上枚举为 COM3），"
  "因此一根 USB 线同时提供供电、烧录和串口。各外设连接见表 4。")
table(["外设", "引脚 / 资源", "说明"],
      [["USART1", "PA9 TX / PA10 RX", "经板载 USB 串口桥接到电脑 COM3，115200 8N1，无流控"],
       ["DHT11", "PC13", "单总线，主机拉低 21 ms 后释放，读 40 位"],
       ["LCD", "FSMC NE4", "320×240，显示时钟、温湿度与串口计数"],
       ["数码管", "FSMC NE3", "TIM7 1 kHz 扫描显示时间"],
       ["按键", "PE0 / PE1 / PE2", "调整时、分、秒"],
       ["软件时基", "TIM6 1 Hz", "PSC 8399、ARR 9999，秒进位"],
       ["调试", "SWD PA13/PA14", "pyocd + CMSIS-DAP，同时用于烧录与读 RAM"],
       ["电脑", "10.3.81.228:8765", "网关 HTTP 服务；手机与电脑同一 Wi-Fi"]],
      [2.4, 4.4, 8.4])

h2("4.2 固件结构")
p("固件沿用实验六工程，保留 LCD、DHT11、TIM6/TIM7、按键等基线，新增三块：")
p("· protocol.c：只做纯字节工作——组帧、算校验、解析七字节时间帧、算星期，不碰硬件，便于单测对照。", indent=False)
p("· app_uart.c：USART1 中断只把字节压进 128 字节环形队列，主循环每轮取一个字节喂状态机；"
  "状态机区分“空闲 / 收到 0xFF 等七字节 / 收七字节中”，收齐后整帧校验，合法才改时钟。", indent=False)
p("· main.c 的 App_Report：比较 dht11.successes/failures 计数，有新样本就发 ENV，有新失败就发 ERR，"
  "并在 LCD 底部显示 rx/tx/ack 计数与 SYNC OK/NG。", indent=False)
p("上电默认时间不再写死。softclock.c 的 SoftClock_Init 直接解析编译器的 __DATE__ 与 __TIME__，"
  "把“烧录这一刻”写进 g_clock；星期由 2000-01-01 起的天数推算。这样即使不点校时，"
  "复位后显示的也是编译当天的日期，而不是课程示例里的旧日期。")

h2("4.3 上位机结构")
p("电脑端只有标准库依赖：http.server 提供页面与 JSON，threading 起串口线程与校时线程，queue 串行化校时任务，"
  "csv 记录样本。文件与职责见表 5。")
table(["文件", "职责"],
      [["host/gateway.py", "串口/模拟设备、帧解析、共享状态、HTTP 服务、校时队列、CSV 记录"],
       ["host/protocol.py", "帧构造与解析、七字节时间帧、星期计算，与固件逐字段对齐"],
       ["host/device_sim.py", "模拟固件：周期 ENV、探测应答、七字节校时、可切换故障 profile"],
       ["host/web/", "index.html、style.css、app.js：每秒轮询、曲线、状态与校时按钮"],
       ["host/tests/test_protocol.py", "协议与模拟器单测 12 项"],
       ["host/tests/test_gateway.py", "网关集成测试 7 项（真实 HTTP + 模拟设备）"],
       ["tools/cdp_shot.py", "用 DevTools 协议按 390 CSS px 截手机版式"]],
      [5.4, 9.8])

h2("4.4 一次采样的时间预算")
p("DHT11 一次读取约 4 ms（21 ms 拉低加 40 位约 3.5 ms），ENV 帧 13 字节在 115200 下约 1.1 ms，"
  "两者相加远小于 2.1 s 的采样周期。串口接收用中断加环形队列，主循环每轮只处理一个字节，"
  "因此 1 Hz 的 TIM6 中断不会被长时间屏蔽，LCD 刷新与数码管扫描也不会被串口突发卡住。")

# ================================================================ 五、关键实现
h1("五、关键实现")

h2("5.1 固件组帧")
p("组帧函数把“帧头、类型、长度、负载、累加和”写成固定顺序，调用者只关心业务字段。"
  "ENV 的负载是 9 字节：flags、温度整数、温度小数、湿度整数、湿度小数、4 字节序号；"
  "ACK 的负载也是 9 字节：结果、2 字节应答序号、6 字节设备时间。")
code(code_slice(os.path.join(SRC, "protocol.c"), "uint8_t Proto_Checksum", "static uint8_t Proto_IsLeap"),
     "代码 5-1  protocol.c：校验和、ENV/ERR/ACK 组帧")

h2("5.2 固件校时状态机")
p("AppUART_Task 每次只处理一个字节，保证主循环不被长帧占住。收到 0xFF 时清空计数、回一帧 ACK(INVALID) 并打开 300 ms 窗口；"
  "窗口内收满 7 字节就交给 Proto_CheckTimeFrame 做整帧校验，合法则写时钟并回 ACK(OK)，非法回 ACK(INVALID)；"
  "窗口超时回 ACK(TIMEOUT)。这样电脑端永远能拿到一个明确结果，而不是“发了不知道成没成”。")
code(code_slice(os.path.join(SRC, "app_uart.c"), "void AppUART_Task(void)", "void HAL_UART_RxCpltCallback"),
     "代码 5-2  app_uart.c：单字节状态机与校时提交")

h2("5.3 上位机帧解析")
p("FrameParser 是一个只进不出的状态机：先找 A5，再读类型与长度，长度超过 12 就判定为噪声中的假帧头并跳过；"
  "收满 4 + LEN 字节后算累加和，只有校验通过才产出帧对象。它不假设一次 read 正好是一帧，"
  "也不假设帧与帧之间没有粘包，这两点在真实串口上都会发生。")
code(code_slice(os.path.join(HOST, "protocol.py"), "class FrameParser", None),
     "代码 5-3  protocol.py：带长度约束的帧解析器")

h2("5.4 校时交互")
p("校时线程从队列取任务，先发 0xFF 并等 ACK，确认设备进入窗口后再发七字节时间，再等第二帧 ACK；"
  "两次等待各有超时，任何一步失败都会把 fail 原因写进共享状态，页面下一次轮询就能看到，"
  "而不是靠 HTTP 请求本身“假装成功”。")
code(code_slice(os.path.join(HOST, "gateway.py"), "    def _do_sync", "    def _finish_sync"),
     "代码 5-4  gateway.py：探测、发时间、等 ACK")

h2("5.5 网页渲染")
p("页面不做任何协议判断，只把 /api/data 的快照画出来：两条曲线各自用自己的最小值与跨度做归一化，"
  "所以温度 20～30 ℃ 与湿度 40～90 %RH 能画在同一张图里而不会互相压扁；"
  "历史为空时保留网格与坐标轴，让“还没有数据”和“数据为 0”看起来不一样。")
code(code_slice(os.path.join(HOST, "web", "app.js"), "function drawChart", "function render"),
     "代码 5-5  app.js：各曲线独立量程的趋势图")

# ================================================================ 六、调试过程
h1("六、调试过程")

h2("6.1 上电即 Lockup：链接器把向量表丢了")
p("固件第一次烧到板上，串口一个字节都没有。用 pyocd 连上读内核状态，PC=0xF892F000，属于 Core Lockup；"
  "再读 Flash 开头 8 字节，得到 D0 0C F8 DF F8 92 F0 00，说明 0x08000000 处不是“栈顶 + 复位向量”，"
  "而是被当成普通代码排在了最前面。")
p("原因在链接脚本：build_armcc.sh 只给了 --ro-base、--rw-base 与 --entry Reset_Handler，没有要求保留 startup 的 RESET 段，"
  "armlink 认为该段没有被引用就丢弃了，向量表随之消失，复位后 SP/PC 全错，中断也无法进入，"
  "DHT11 的 EXTI 自然一直不触发。")
p("修复是显式给一个 scatter 文件：把 startup_stm32f407xx.o 的 RESET 段放在 0x08000000 最前，"
  "再放 InRoot$$Sections 与其余只读段，RAM 放 RW/ZI；链接命令改为 --scatter。重新烧录后镜像开头变为 "
  "B0 06 00 20 9D 01 00 08，即 SP=0x200006B0、复位入口 0x0800019D，串口立刻开始出帧。"
  "这个问题的教训是：换链接方式时不能只看“编译通过”，要检查镜像第一个字是不是合法的栈顶。")

h2("6.2 ENV 长度写成 8，所有样本被静默丢弃")
p("联调初期网页一直 0 个样本，但串口助手能看到成串的 A5 01 09 …。把固件的 PROTO_ENV_LEN 与上位机 ENV_LEN 对照，"
  "发现两处都写成了 8，而实际负载是 9 字节（flags、温度整数/小数、湿度整数/小数、4 字节序号）。"
  "解析器按 8 字节算长度，帧尾差一个字节，累加和永远对不上，于是每一帧都被当成坏帧丢掉，"
  "统计里的 crc_errors 却没人看。把两端常量都改成 9 后，样本、历史、曲线立即恢复。")

h2("6.3 上电时间：从写死日期改成编译时刻")
p("原先 SoftClock_Init 写死 2026-11-28 09:41:33，只是为了对齐课程示例。实际使用时每次复位都回到这个旧日期，"
  "必须先点一次校时才正确。改成解析 __DATE__（如 \"Dec  1 2026\"）与 __TIME__（如 \"16:48:05\"），"
  "把编译时刻直接写进时钟，复位后显示的就是烧录当天；星期用 2000-01-01 起的天数推算，"
  "公式为 ((days + 5) % 7) + 1。这样“上电即今天”，校时只负责把秒级误差修正到电脑时间。")

h2("6.4 Edge 的 500 px 最小窗口")
p("用 msedge --headless --screenshot --window-size=390,1700 截手机版式，右侧总被裁掉。写了一个临时页面打印 "
  "innerWidth，得到 504，才确认 Chromium 的窗口有约 500 px 的最小宽度，--window-size 小于该值不生效。"
  "改用 DevTools 协议的 Emulation.setDeviceMetricsOverride 指定 390×1700、deviceScaleFactor=2，"
  "再 Page.captureScreenshot，得到真正的手机视口截图。")

h2("6.5 三个测试用例先失败了")
p("19 项测试最初有 3 项红。逐项看都不是实现错，而是用例本身写错：拆包用例把 A5 FF 插进好帧中间，"
  "等于人为造了一个新帧头；星期用例用了 1999-12-31，超出固件 2000～2099 的范围；"
  "过期用例在网关刚启动、还没有样本时就断言 sample 非空，而“在线但无样本”按设计就是 stale。"
  "分别改成“前缀噪声 + 分片喂入”“2000/2099 边界”“先等到样本再等到 7 s”后全绿。")

h2("6.6 传感器链路的稳定性")
p("真机上的 DHT11 并不总是稳定：2026-12-01 16:53–16:56 一段能稳定收到 ENV（23.1 ℃、47.0 %RH），"
  "重烧固件后同一块板子连续上报 ERR 2（脉宽异常），中间没有改解析代码。用串口时间戳确认采样节奏仍是 2.1 s，"
  "说明主循环和定时器正常，问题在 DHT11 一侧（接线、供电或模块本身），不在软件。"
  "处理方式是不掩盖：ERR 照常上报，网页保留上一次有效值并标“传感器异常”，等下一帧 ENV 到达再自动恢复。")

# ================================================================ 七、测试结果
h1("七、测试结果")

h2("7.1 测试环境")
table(["项目", "取值"],
      [["开发板", "STM32F407ZET6 核心板，板载 CMSIS-DAP（jixin.pro CMSIS-DAP_XH）"],
       ["烧录 / 调试", "pyocd 0.46.1，target stm32f407ze；SWD 连接"],
       ["串口", "COM3（板载 USB 串口桥），115200 8N1"],
       ["电脑", "Windows，Python 3，10.3.81.228"],
       ["网页地址", "http://10.3.81.228:8765（手机与电脑同一 Wi-Fi）"],
       ["数据来源", "真机为主；T7、T8、T10 用 device_sim.py 注入故障，其余为真实硬件"]],
      [3.2, 11.8])

h2("7.2 验收用例")
p("十项验收按“输入—预期—实际—证据—结论”记录，见表 7。真机无法完成的项（如拔插 USB）明确写“未实测”，"
  "不用模拟结果冒充。")
table(["编号", "输入 / 操作", "预期", "实际", "证据", "结论"],
      [["T1", "烧录后复位运行", "LCD、时钟、采集继续工作", "串口持续输出 ENV，LCD 显示时钟与温湿度，网页数据同步更新", "图 5、代码 C-2", "通过（实机）"],
       ["T2", "串口助手 115200 观察", "每次有效采样一条完整 ENV，失败一条 ERR", "13 B ENV / 9 B ERR，crc_errors=0", "代码 C-2", "通过（实机）"],
       ["T3", "电脑浏览器 127.0.0.1:8765", "数值与历史持续更新，不重开串口", "seq 连续递增，history 封顶 180，刷新不重置", "图 5、/api/data", "通过（实机）"],
       ["T4", "手机访问 10.3.81.228:8765", "与电脑显示一致", "390 CSS px 视口下版式正常，数据一致", "图 5、图 6", "通过（实机）"],
       ["T5", "点击校时按钮", "收到 TIME 确认后显示成功", "202 排队→ok，往返 299 ms，设备时间=电脑时间", "图 5、sync 字段", "通过（实机）"],
       ["T6", "下发 2026-02-30 10:00:00", "ACK INVALID，时钟不变", "ACK result=1，设备时间保持 16:56:51", "表 8、代码 C-2", "通过（实机）"],
       ["T7", "模拟传感器持续失败", "保留上次读数与时间并标异常", "保留 25.3 ℃/77.3 %RH，显示“传感器异常·脉宽异常”", "图 7", "通过（模拟注入）"],
       ["T8", "停止有效样本超过 7 s", "网页标过期", "显示“数据过期”，旧值与时间保留", "图 8", "通过（模拟注入）"],
       ["T9", "拔插 USB", "断开显示未连接，恢复后继续接收", "未在真机上拔插；网关重连与未连接显示由模拟覆盖", "—", "未实测"],
       ["T10", "停止网关后刷新页面", "提示不可用，不显示成功", "页面红字“无法连接上位机”，按钮禁用", "图 9", "通过（注入）"]],
      [1.1, 3.0, 3.3, 4.4, 2.2, 1.2])

h2("7.3 校时协议的真实应答")
p("用串口直接发探测与时间帧，抓到的 ACK 如表 8。第一行是 0xFF 探测的应答（result=1 INVALID），"
  "第二行下发 2026-02-30，设备判非法、时钟不变；第三行下发合法时间，result=0 且回带写入后的时间。"
  "三行都带递增的 ack_seq，可用于和页面上的请求编号对照。")
table(["步骤", "下发", "设备 ACK（十六进制）", "结果"],
      [["探测", "FF", "A5 03 09 01 0B 00 1A 0C 01 10 38 33 5F", "INVALID，窗口打开"],
       ["非法日期", "1A 02 1E 0A 00 00 2C", "A5 03 09 01 0C 00 1A 0C 01 10 38 33 60", "INVALID，时钟保持 16:56:51"],
       ["合法日期", "1A 0C 01 11 05 00 07", "A5 03 09 00 0E 00 1A 0C 01 11 05 00 FC", "OK，时钟写为 17:05:00"]],
      [1.8, 4.0, 7.6, 1.8])

h2("7.4 页面与状态截图")
p("图 5 是手机视口下的正常采集页面：真机（串口 COM3 在线）、23.1 ℃、47.0 %RH，曲线为 180 点窗口内的真实样本，"
  "底部显示“开发板已确认校时成功”；图 6 是同一次运行的桌面浏览器版式，温湿度并排、状态与趋势同屏。"
  "串口侧的原始帧见附录 C 的代码 C-2。")
shot("real_phone.png", "图 5  手机版式：真机数据、曲线与校时结果（390 CSS px 视口）", width=6.2)
shot("real_desktop.png", "图 6  桌面浏览器版式：温湿度并排、趋势与状态", width=13.0)
shot("phone_error.png", "图 7  传感器异常：保留最后一次有效读数，红色标注异常原因", width=5.6)
shot("phone_stale.png", "图 8  数据过期：超过 7 s 无有效样本，旧值与时间保留", width=5.6)
shot("phone_nogw.png", "图 9  网关不可用：页面明确提示无法连接，校时按钮禁用", width=5.6)
p("图 7、图 8 由 device_sim.py 的 failing / stops 配置产生，用于验证“故障时页面怎么表现”；"
  "它们的协议与真机一致，但数据源不是硬件。图 9 是在已打开的页面上注入网络失败（页面上下文保持），"
  "用来验证网关停止后的表现，同样没有伪造成功。正文对三类证据分别标注。")

h2("7.5 自动化测试")
p("协议与网关共 19 项测试，全部通过（python -m unittest discover -s host/tests -v，约 27 s）："
  "协议层覆盖组帧、拆包、噪声、粘包、累加和、七字节时间帧、非法日期与星期；"
  "网关层用真实 HTTP 服务加模拟设备，覆盖正常采集、断线、过期、校时成功/失败与 CSV 落盘。")
table(["测试文件", "项数", "覆盖点"],
      [["test_protocol.py", "12", "ENV/ERR/ACK 组帧、分片与噪声、校验和、时间帧 XOR、非法日期、星期"],
       ["test_gateway.py", "7", "HTTP 快照、202 排队、ACK 成功/失败、过期状态、CSV 表头与追加"]],
      [4.6, 1.6, 9.0])

h2("7.6 一个真实排错案例")
p("最花时间的问题是“烧录后完全没反应”。表面看像串口波特率错或程序没跑，但先用 pyocd 读 PC 得到 0xF892F000（Lockup），"
  "再读 Flash 首 8 字节发现不是向量表，才把方向从“串口/时钟”转到“链接结果”。"
  "补 scatter 文件保留 RESET 段后一次通过。这个过程说明：嵌入式排错要先确认“CPU 到底跑到哪”，"
  "再怀疑外设；否则会在波特率、引脚复用上绕很久。")

# ================================================================ 八、功能边界
h1("八、功能边界与未完成项")
p("（1）没有 RTC：软件时钟靠 TIM6 进位，复位后回到编译时刻（__DATE__/__TIME__），断电不保持；"
  "午夜只进位时分秒，不自动跨日，需要靠校时修正。")
p("（2）七字节下行帧没有帧头，必须依赖 0xFF 探测建立边界；若电脑在设备收帧中途强行插入数据，"
  "整帧会被判非法而不是被“猜”着接受，这是有意的取舍。")
p("（3）网关不扫描串口：端口名变化（例如换 USB 口）需要重启并指定新端口。")
p("（4）网页无鉴权：同一局域网内任何人都能打开页面与点校时，只适合课程演示。")
p("（5）T9 拔插未实测：没有在不破坏接线的前提下做物理拔插；断线检测与重连由模拟覆盖，报告已标注。")
p("（6）T7、T8、T10 的数据源是模拟注入，不是真实传感器故障；结论只说明页面与网关的行为，"
  "不代表 DHT11 在真实故障下的电气表现。")

# ================================================================ 九、结论
h1("九、结论")
p("本实验把“串口字节流”做成了可缓存、可远程查看、可反向校时的完整链路：开发板只负责采集与上报，"
  "电脑负责解析、缓存与 HTTP，手机只负责展示与触发。上行用带长度与累加和的自描述帧，"
  "下行用“探测 + 七字节 + 整帧校验”的方式解决无帧头问题；页面用每秒轮询缓存的方式，"
  "把“最新值、历史、状态、时效”分开表达，故障时不伪造成功。")
p("在真机上完成 T1～T6 与 T10，并用模拟注入补齐 T7/T8 的页面行为；19 项自动化测试全部通过。"
  "过程中真正有价值的是两个“看不见”的问题：链接器丢向量表导致 Lockup，以及 ENV 长度差一个字节导致整帧被丢。"
  "它们都不是业务逻辑错，而是“编译/协议边界”错，只能靠读镜像头、对数帧长这种底层手段定位。")
p("后续可以做的是：把软件时钟换成 RTC 或加电池备份、让网关自动枚举串口、给网页加简单鉴权，"
  "以及把 T9 的拔插测试补成真实操作。")

# ================================================================ 附录
h1("附录 A  交付文件清单")
table(["文件", "说明"],
      [["lab7/UartDhtLab/", "Keil 工程（Core、Drivers、MDK-ARM），可直接编译下载"],
       ["lab7/UartDhtLab.hex / .bin / .axf", "构建产物（Code 12428 B，RO 12968 B）"],
       ["lab7/UartWeb.sct", "armlink scatter 文件，保证向量表在 0x08000000"],
       ["lab7/build_armcc.sh", "命令行构建脚本（AC5 + MicroLIB）"],
       ["lab7/host/gateway.py", "上位机网关（串口/模拟 + HTTP + 校时 + CSV）"],
       ["lab7/host/protocol.py / device_sim.py", "Python 协议实现与模拟设备"],
       ["lab7/host/tests/", "19 项协议与网关测试"],
       ["lab7/host/web/", "网页前端（index.html、style.css、app.js）"],
       ["lab7/figure/", "报告示意图 4 张"],
       ["lab7/shots/", "网页与状态截图"],
       ["lab7/tools/cdp_shot.py", "手机尺寸截图工具（CDP 设备模拟）"],
       ["操作步骤.md", "从接线、烧录到手机访问的完整步骤"]],
      [6.8, 8.4])

h1("附录 B  启动命令")
p("（1）烧录与复位：")
code("pyocd flash -t stm32f407ze UartDhtLab.hex\npyocd reset -t stm32f407ze",
     "代码 B-1  烧录与复位", size=9)
p("（2）启动网关（真实串口）：")
code("python host/gateway.py --port COM3 --http-port 8765",
     "代码 B-2  真实硬件模式", size=9)
p("（3）没有硬件时用模拟设备（协议与固件一致）：")
code("python host/gateway.py --sim --sim-profile normal --http-port 8765",
     "代码 B-3  模拟模式", size=9)
p("（4）运行测试：")
code("python -m unittest discover -s host/tests -v",
     "代码 B-4  19 项测试", size=9)

h1("附录 C  数据样例")
p("（1）/api/data 的关键字段（真机，2026-12-01 16:55）：")
code('{"device": {"mode": "serial", "port": "COM3", "online": true,\n'
     '            "clock": "2026-12-01 16:54:45"},\n'
     ' "sample": {"seq": 59, "temp": 23.1, "humi": 47.0,\n'
     '            "received_at_str": "2026-12-01 16:55:36", "age_s": 0.9},\n'
     ' "sensor_state": "ok",\n'
     ' "sync": {"state": "ok", "id": 1, "took_ms": 299,\n'
     '          "device_time": "2026-12-01 16:54:45"},\n'
     ' "stats": {"frames": 56, "env": 54, "err": 2, "crc_errors": 0}}',
     "代码 C-1  真实设备的 JSON 快照", size=8.5)
p("（2）串口原始帧（同一时段）：")
code("A5 01 09 01 16 08 2F 00 54 00 00 00 51   ENV 22.8 ℃ / 47.0 %RH / seq 84\n"
     "A5 03 09 01 0B 00 1A 0C 01 10 38 33 5F   探测应答 ACK INVALID\n"
     "A5 03 09 00 0E 00 1A 0C 01 11 05 00 FC   校时成功 ACK OK 17:05:00",
     "代码 C-2  真实串口帧示例", size=8.5)
p("（3）CSV 前几行（host/logs/samples.csv）：")
code("time,seq,temperature,humidity\n"
     "2026-12-01 16:53:44,1,23.4,48.0\n"
     "2026-12-01 16:53:46,2,23.4,48.0\n"
     "2026-12-01 16:53:48,3,23.2,68.0",
     "代码 C-3  样本记录", size=8.5)

add_page_number()
OUT = os.path.join(HERE, "《实验七 串口上报与手机网页监测 实验报告》.docx")
doc.save(OUT)
print("saved", OUT, os.path.getsize(OUT))
