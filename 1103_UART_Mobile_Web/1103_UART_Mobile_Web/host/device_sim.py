"""设备侧模拟器：按固件 app_uart.c / protocol.c 的同一套规则响应。

只用于没有开发板时的联调、网页截图与自动化测试；界面上始终标注“模拟”。
接上真实开发板后，网关走 --port COMx，本文件完全不参与。
"""

import datetime
import math
import random

import protocol as P

PROFILES = ("normal", "faulty", "dead", "checksum", "failing", "silent", "stops")


class DeviceSim:
    def __init__(self, profile="normal", period=2.1, seed=7,
                 base_time=datetime.datetime(2026, 11, 29, 12, 53, 19)):
        if profile not in PROFILES:
            raise ValueError("unknown profile: %s" % profile)
        self.profile = profile
        self.period = period
        self.rng = random.Random(seed)
        self.base_time = base_time
        self.t0 = None
        self.tx = bytearray()
        self.rx_state = 0
        self.time_buf = bytearray()
        self.window = 0.0
        self.seq = 0
        self.ack = 0
        self.reads = 0
        self.temp = 23.4
        self.humi = 63.0
        self.err_code = None
        self.last_emit = None
        self.stopped = False

    # ---------------------------------------------------------------- 时间
    def _now(self, clock):
        if self.t0 is None:
            self.t0 = clock
        return clock

    def device_time(self, clock):
        self._now(clock)
        return self.base_time + datetime.timedelta(seconds=clock - self.t0)

    # ---------------------------------------------------------------- 采样
    def _read_sensor(self):
        """返回 (temp, humi) 或抛 ValueError 表示本次采集失败。"""
        self.reads += 1
        phase = self.reads * 0.35
        self.temp = 23.4 + 2.2 * math.sin(phase) + self.rng.uniform(-0.3, 0.3)
        self.humi = 63.0 + 15.0 * math.sin(phase * 0.7 + 0.6) + self.rng.uniform(-1.0, 1.0)
        self.temp = round(max(5.0, min(45.0, self.temp)), 1)
        self.humi = round(max(20.0, min(98.0, self.humi)), 1)

        if self.profile == "faulty" and self.reads % 3 == 0:
            raise ValueError("pulse")
        if self.profile == "failing" and self.reads > 3:
            raise ValueError("pulse")
        if self.profile == "dead":
            raise ValueError("timeout")
        if self.profile == "checksum" and self.reads % 2 == 0:
            raise ValueError("checksum")
        return self.temp, self.humi

    def _emit_sample(self, clock):
        if self.profile == "silent" or self.stopped:
            return
        if self.profile == "stops" and self.reads >= 4:
            self.stopped = True
            return
        try:
            temp, humi = self._read_sensor()
        except ValueError as exc:
            code = {"timeout": P.ERR_TIMEOUT, "pulse": P.ERR_PULSE,
                    "checksum": P.ERR_CHECKSUM}[str(exc)]
            self.seq += 1
            self.tx.extend(P.build_err(code, self.seq))
            self.err_code = code
            return
        self.seq += 1
        self.err_code = None
        ti = int(temp)
        tf = int(round((temp - ti) * 10))
        hi = int(humi)
        hf = int(round((humi - hi) * 10))
        self.tx.extend(P.build_env(ti, tf, hi, hf, self.seq))

    # ---------------------------------------------------------------- 收字节
    def _send_ack(self, result, clock):
        self.ack = (self.ack + 1) & 0xFFFF
        self.tx.extend(P.build_ack(result, self.ack, self.device_time(clock)))

    def handle_bytes(self, data, clock):
        for b in data:
            if self.rx_state == 0:
                if b == P.PROBE:
                    self.time_buf.clear()
                    self.window = clock
                    self.rx_state = 1
                    self._send_ack(P.ACK_INVALID, clock)
                continue

            if b == P.PROBE and not self.time_buf:
                self.window = clock
                self._send_ack(P.ACK_INVALID, clock)
                continue

            self.time_buf.append(b)
            self.window = clock
            if len(self.time_buf) < P.TIME_LEN:
                continue

            frame = bytes(self.time_buf)
            self.time_buf.clear()
            self.rx_state = 0
            dt, err = P.parse_time_frame(frame)
            if dt is None:
                self._send_ack(err, clock)
                continue
            # 设备本地时间直接采用电脑时间（模拟器没有晶振误差）
            self.base_time = dt
            self.t0 = clock
            self._send_ack(P.ACK_OK, clock)

    # ---------------------------------------------------------------- 周期
    def tick(self, clock):
        if self.t0 is None:
            self.t0 = clock
        if self.last_emit is None:
            self.last_emit = clock - self.period + 0.6
        if clock - self.last_emit >= self.period:
            self.last_emit = clock
            self._emit_sample(clock)
        if self.rx_state == 1 and not self.time_buf and clock - self.window > 0.3:
            self.rx_state = 0
            # 固件在超时时也回一帧 ACK(TIMEOUT)
            self._send_ack(P.ACK_TIMEOUT, clock)
