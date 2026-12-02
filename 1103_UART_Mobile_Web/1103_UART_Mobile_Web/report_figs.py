# -*- coding: utf-8 -*-
"""生成实验七报告插图（PIL 绘制，不依赖 matplotlib）。

输出到 lab7/figure/：
  fig_system.png  系统总体框图
  fig_frame.png   上下行帧格式
  fig_seq.png     采集、上报与校时时序
  fig_state.png   网页数据状态判定
"""

import math
import os

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
FIG = os.path.join(HERE, "figure")
os.makedirs(FIG, exist_ok=True)

CN = "C:/Windows/Fonts/simhei.ttf"
MONO = "C:/Windows/Fonts/consola.ttf"
BLACK = (32, 34, 38)
BLUE = (28, 76, 156)
LIGHT = (238, 242, 248)
WHITE = (255, 255, 255)
GRAY = (120, 128, 140)
TEAL = (18, 120, 110)
RED = (190, 45, 45)
AMBER = (170, 110, 20)
GREEN = (30, 130, 70)


def font(px, path=CN):
    return ImageFont.truetype(path, px)


def new(w, h, bg=WHITE):
    img = Image.new("RGB", (w, h), bg)
    return img, ImageDraw.Draw(img)


def box(d, xy, w, h, text, fill=LIGHT, outline=BLUE, fs=24, color=BLACK, r=14, lw=3):
    x, y = xy
    d.rounded_rectangle([x, y, x + w, y + h], radius=r, fill=fill, outline=outline, width=lw)
    lines = text.split("\n")
    f = font(fs)
    lh = fs + 10
    total = lh * len(lines) - 10
    cy = y + (h - total) // 2
    for i, ln in enumerate(lines):
        tw = d.textlength(ln, font=f)
        d.text((x + (w - tw) / 2, cy + i * lh), ln, font=f, fill=color)


def arrow(d, p1, p2, label=None, color=BLUE, lw=3, fs=20, both=False, off=(0, -30), dash=False):
    if dash:
        n = 14
        for i in range(n):
            if i % 2 == 0:
                a = (p1[0] + (p2[0] - p1[0]) * i / n, p1[1] + (p2[1] - p1[1]) * i / n)
                b = (p1[0] + (p2[0] - p1[0]) * (i + 1) / n, p1[1] + (p2[1] - p1[1]) * (i + 1) / n)
                d.line([a, b], fill=color, width=lw)
    else:
        d.line([p1, p2], fill=color, width=lw)
    ang = math.atan2(p2[1] - p1[1], p2[0] - p1[0])
    L = 14
    heads = (p2, p1) if both else (p2,)
    for s in heads:
        a = ang if s is p2 else ang + math.pi
        d.polygon([s,
                   (s[0] - L * math.cos(a - 0.38), s[1] - L * math.sin(a - 0.38)),
                   (s[0] - L * math.cos(a + 0.38), s[1] - L * math.sin(a + 0.38))], fill=color)
    if label:
        f = font(fs)
        mx = (p1[0] + p2[0]) / 2
        my = (p1[1] + p2[1]) / 2
        lines = label.split("\n")
        lh = fs + 6
        wmax = max(d.textlength(ln, font=f) for ln in lines)
        h = lh * len(lines) - 6
        x0 = mx - wmax / 2 - 8
        y0 = my + off[1] - 4
        d.rectangle([x0, y0, x0 + wmax + 16, y0 + h + 8], fill=WHITE)
        for i, ln in enumerate(lines):
            d.text((mx - d.textlength(ln, font=f) / 2, y0 + i * lh), ln, font=f, fill=color)


# ---------------------------------------------------------------- 总体框图
def fig_system():
    img, d = new(1900, 820)
    d.text((50, 30), "图 1  系统总体框图：开发板只负责串口，电脑把字节流变成网页", font=font(26), fill=GRAY)

    box(d, (50, 320), 200, 140, "DHT11\n温湿度传感器\n单总线 41 bit", fs=23)

    d.rounded_rectangle([300, 150, 800, 700], radius=22, outline=BLUE, width=4, fill=(247, 250, 255))
    d.text((322, 166), "STM32F407ZET6  @168 MHz", font=font(26), fill=BLUE)
    inner = [
        ("DHT11 采集\nPC13 + EXTI\n测脉宽", (320, 215), (225, 115)),
        ("软件时基\nTIM6 1 Hz\nTIM7 1 kHz", (555, 215), (225, 115)),
        ("LCD 状态页\n时钟 / 温度\n串口计数", (320, 375), (225, 115)),
        ("USART1 协议\n组帧上行\n解析校时", (555, 375), (225, 115)),
    ]
    for text, (x, y), (w, h) in inner:
        box(d, (x, y), w, h, text, fs=17, fill=(255, 255, 255))
    d.text((322, 540), "主循环：AppUART_Task() 每轮最多处理 1 字节；\n"
                        "App_Report() 用 successes/failures 判断是否产生新样本。",
           font=font(20), fill=BLACK)

    d.rounded_rectangle([980, 150, 1580, 700], radius=22, outline=TEAL, width=4, fill=(246, 252, 250))
    d.text((1002, 166), "电脑上位机  gateway.py  :8765", font=font(26), fill=TEAL)
    pc = [
        ("串口线程  pyserial 115200\n或 --sim 模拟设备", (1000, 215), (560, 95)),
        ("解析  A5 帧头 + LEN + 累加和\nENV / ERR / ACK 三种类型", (1000, 335), (560, 95)),
        ("共享状态  最新样本 / 180 点历史 / CSV\n传感器状态与数据时效", (1000, 455), (560, 95)),
        ("HTTP 线程  静态页 + /api/data + /api/sync\n校时队列：0xFF → 7 B", (1000, 575), (560, 95)),
    ]
    for text, (x, y), (w, h) in pc:
        box(d, (x, y), w, h, text, fs=19, fill=(255, 255, 255), outline=TEAL)

    box(d, (1690, 330), 190, 150, "手机浏览器\n同一 Wi-Fi\n或电脑热点", fs=22, outline=GREEN)

    arrow(d, (250, 390), (300, 390))
    d.text((258, 330), "单总线", font=font(17), fill=BLUE)
    arrow(d, (800, 270), (980, 270))
    d.text((806, 232), "上行帧", font=font(17), fill=BLUE)
    d.text((806, 283), "ENV/ERR", font=font(17), fill=BLUE)
    arrow(d, (980, 350), (800, 350), color=TEAL, dash=True)
    d.text((806, 360), "0xFF + 7 B", font=font(17), fill=TEAL)
    arrow(d, (1690, 380), (1580, 380))
    d.text((1588, 342), "GET", font=font(17), fill=GREEN)
    d.text((1588, 392), "JSON", font=font(17), fill=GREEN)
    d.text((1002, 730), "校时链路：按钮 → POST /api/sync → 0xFF → ACK(INVALID) → 7 B 时间 → ACK(OK)", font=font(18), fill=GRAY)

    img.save(os.path.join(FIG, "fig_system.png"))
    return "fig_system.png"


# ---------------------------------------------------------------- 帧格式
def fig_frame():
    img, d = new(1800, 880)
    d.text((50, 26), "图 2  上下行帧格式（多字节字段低字节在前）", font=font(24), fill=GRAY)

    def row(y, name, cells, color=BLUE, fs=20):
        d.text((50, y + 18), name, font=font(22), fill=BLACK)
        x = 300
        w = 116
        for label in cells:
            d.rectangle([x, y, x + w - 6, y + 58], fill=(255, 255, 255), outline=color, width=2)
            f = font(fs)
            tw = d.textlength(label, font=f)
            d.text((x + (w - 6 - tw) / 2, y + 14), label, font=f, fill=BLACK)
            x += w

    row(75, "ENV 13 B", ["A5", "01", "09", "flags", "T整", "T小", "H整", "H小",
                         "seq0", "seq1", "seq2", "seq3", "SUM"])
    row(185, "ERR 9 B", ["A5", "02", "05", "code", "seq0", "seq1", "seq2", "seq3", "SUM"])
    row(295, "ACK 13 B", ["A5", "03", "09", "res", "ack0", "ack1", "yy", "mm", "dd",
                          "hh", "mi", "ss", "SUM"], color=TEAL)
    row(405, "时间 7 B", ["yy", "mm", "dd", "hh", "mi", "ss", "XOR^5A"], color=GREEN)
    row(515, "探测 1 B", ["FF"], color=RED)

    notes = [
        "LEN 是负载字节数：ENV 9、ERR 5、ACK 9；整帧长度 = 4 + LEN。",
        "SUM = 帧头起前 4+LEN 字节累加和取低 8 位；parser 用 LEN 判断边界，超过 12 B 直接丢弃这个 A5。",
        "ACK.result：0 OK，1 INVALID（字段/日期非法），2 CHECKSUM，3 TIMEOUT（300 ms 窗内没凑满 7 B）。",
        "七字节时间帧没有帧头，必须紧跟在 0xFF 探测之后 300 ms 内到达；XOR^5A 是前 6 字节异或再异或 0x5A。",
    ]
    y = 620
    for n in notes:
        d.text((60, y), "· " + n, font=font(21), fill=BLACK)
        y += 46

    img.save(os.path.join(FIG, "fig_frame.png"))
    return "fig_frame.png"


# ---------------------------------------------------------------- 时序
def fig_seq():
    img, d = new(1650, 1020)
    d.text((50, 26), "图 3  周期采集、网页轮询与一键校时的时序", font=font(24), fill=GRAY)

    xs = [150, 560, 980, 1370]
    names = ["DHT11", "STM32", "电脑上位机", "手机网页"]
    top = 90
    bottom = 960
    for x, n in zip(xs, names):
        d.rectangle([x - 95, top, x + 95, top + 52], fill=LIGHT, outline=BLUE, width=2)
        f = font(23)
        d.text((x - d.textlength(n, font=f) / 2, top + 10), n, font=f, fill=BLACK)
        d.line([x, top + 52, x, bottom], fill=GRAY, width=2)

    def msg(y, a, b, text, color=BLUE, dash=False, fs=19, dy=-32):
        x1, x2 = xs[a], xs[b]
        arrow(d, (x1, y), (x2, y), None, color=color, dash=dash, lw=2)
        f = font(fs)
        tw = d.textlength(text, font=f)
        mx = (x1 + x2) / 2
        d.rectangle([mx - tw / 2 - 6, y + dy - 2, mx + tw / 2 + 6, y + dy + fs + 4], fill=WHITE)
        d.text((mx - tw / 2, y + dy), text, font=f, fill=color)

    def note(y, text):
        d.rectangle([470, y, 1050, y + 62], outline=AMBER, width=2, fill=(255, 252, 244))
        d.text((486, y + 8), text, font=font(18), fill=AMBER)

    msg(190, 0, 1, "读取 40 位温湿度（约 4 ms）")
    msg(235, 1, 0, "返回 40 位原始数据", dash=True, dy=10)

    note(270, "校验和 + 范围检查 → 更新 LCD；成功发 ENV，失败发 ERR")

    msg(395, 1, 2, "ENV 13 B（温度 / 湿度 / 序号）")
    msg(440, 1, 2, "ERR 9 B（错误码 / 序号）", color=RED, dash=True)

    msg(520, 3, 2, "GET /api/data（页面每秒轮询）")
    msg(575, 2, 3, "缓存 JSON：最新样本、状态、180 点历史", color=TEAL, dash=True)

    msg(620, 3, 2, "POST /api/sync（点击按钮）")
    msg(670, 2, 1, "0xFF 边界探测")
    msg(725, 1, 2, "ACK(result=1 INVALID)，打开 300 ms 窗", color=TEAL, dash=True)
    msg(790, 2, 1, "7 B：yy mm dd hh mi ss XOR", dy=10)

    note(835, "整帧校验 → 合法才写时钟 → 回 ACK(0 OK) + 设备时间")

    msg(935, 2, 3, "202 已排队；下一次 GET 显示成功", color=GREEN, dash=True)

    img.save(os.path.join(FIG, "fig_seq.png"))
    return "fig_seq.png"


# ---------------------------------------------------------------- 状态机
def fig_state():
    img, d = new(1740, 660)
    d.text((50, 24), "图 4  网页“传感器状态”的判定顺序", font=font(24), fill=GRAY)

    def diamond(cx, cy, text, color=BLUE):
        w, h = 210, 100
        d.polygon([(cx, cy - h // 2), (cx + w // 2, cy), (cx, cy + h // 2), (cx - w // 2, cy)],
                  fill=WHITE, outline=color, width=3)
        f = font(20)
        tw = d.textlength(text, font=f)
        d.text((cx - tw / 2, cy - 14), text, font=f, fill=BLACK)

    def out(x, y, title, sub, color):
        d.rounded_rectangle([x, y, x + 250, y + 120], radius=14, fill=WHITE, outline=color, width=3)
        f1, f2 = font(26), font(18)
        d.text((x + (250 - d.textlength(title, font=f1)) / 2, y + 16), title, font=f1, fill=color)
        d.text((x + (250 - d.textlength(sub, font=f2)) / 2, y + 66), sub, font=f2, fill=BLACK)

    out(40, 240, "每秒取快照", "GET /api/data", GRAY)
    diamond(390, 300, "串口在线?")
    diamond(680, 300, "最近帧 ERR?")
    diamond(970, 300, "样本 < 7 s?")
    out(1130, 240, "采集正常", "页面显示实时值", GREEN)

    out(265, 480, "未连接", "不显示上次数据", RED)
    out(555, 480, "传感器异常", "保留旧值并标错", AMBER)
    out(845, 480, "数据过期", "保留旧值 + 时效", GRAY)

    arrow(d, (290, 300), (285, 300))
    arrow(d, (495, 300), (575, 300))
    d.text((500, 262), "是", font=font(18), fill=GREEN)
    arrow(d, (785, 300), (865, 300))
    d.text((790, 262), "否", font=font(18), fill=GREEN)
    arrow(d, (1075, 300), (1130, 300))
    d.text((1082, 262), "是", font=font(18), fill=GREEN)

    arrow(d, (390, 350), (390, 480))
    d.text((398, 400), "否", font=font(18), fill=RED)
    arrow(d, (680, 350), (680, 480))
    d.text((688, 400), "是", font=font(18), fill=AMBER)
    arrow(d, (970, 350), (970, 480))
    d.text((978, 400), "否", font=font(18), fill=GRAY)

    d.text((50, 620), "说明：先判断串口是否打开，再判断最近一帧是 ENV 还是 ERR，最后看最新有效样本的时间戳；"
                      "三者都不满足时才显示“采集正常”。", font=font(18), fill=BLACK)

    img.save(os.path.join(FIG, "fig_state.png"))
    return "fig_state.png"


if __name__ == "__main__":
    print(fig_system())
    print(fig_frame())
    print(fig_seq())
    print(fig_state())
