"""实验7 串口上报协议（与固件 Core/Src/protocol.c 一一对应）。

上行帧：A5 TYPE LEN payload SUM
  ENV 0x01 LEN=9  flags, temp_i, temp_f, humi_i, humi_f, seq(4, LE)
  ERR 0x02 LEN=5  code, seq(4, LE)
  ACK 0x03 LEN=9  result, ack_seq(2, LE), yy, mm, dd, hh, mi, ss

下行：
  0xFF                        探测，设备回 ACK(INVALID)
  7 字节 [yy,mm,dd,hh,mi,ss] + XOR 校验（前 6 字节异或 0x5A）
"""

MAGIC = 0xA5
TYPE_ENV = 0x01
TYPE_ERR = 0x02
TYPE_ACK = 0x03

ENV_LEN = 9
ERR_LEN = 5
ACK_LEN = 9
MAX_FRAME = 16

PROBE = 0xFF
TIME_LEN = 7
TIME_XOR = 0x5A

ERR_TIMEOUT = 1
ERR_PULSE = 2
ERR_CHECKSUM = 3

ACK_OK = 0
ACK_INVALID = 1
ACK_CHECKSUM = 2
ACK_TIMEOUT = 3

RESULT_TEXT = {
    ACK_OK: "校时成功",
    ACK_INVALID: "日期字段非法",
    ACK_CHECKSUM: "校验字节错",
    ACK_TIMEOUT: "帧内超时",
}

ERR_TEXT = {
    ERR_TIMEOUT: "传感器无响应",
    ERR_PULSE: "脉宽异常",
    ERR_CHECKSUM: "校验和错",
}


def checksum(data: bytes) -> int:
    return sum(data) & 0xFF


def build_env(temp_i, temp_f, humi_i, humi_f, seq) -> bytes:
    payload = bytes([
        0x01,
        temp_i & 0xFF,
        temp_f & 0xFF,
        humi_i & 0xFF,
        humi_f & 0xFF,
        seq & 0xFF,
        (seq >> 8) & 0xFF,
        (seq >> 16) & 0xFF,
        (seq >> 24) & 0xFF,
    ])
    head = bytes([MAGIC, TYPE_ENV, ENV_LEN])
    return head + payload + bytes([checksum(head + payload)])


def build_err(code, seq) -> bytes:
    payload = bytes([
        code & 0xFF,
        seq & 0xFF,
        (seq >> 8) & 0xFF,
        (seq >> 16) & 0xFF,
        (seq >> 24) & 0xFF,
    ])
    head = bytes([MAGIC, TYPE_ERR, ERR_LEN])
    return head + payload + bytes([checksum(head + payload)])


def build_ack(result, ack_seq, dt) -> bytes:
    payload = bytes([
        result & 0xFF,
        ack_seq & 0xFF,
        (ack_seq >> 8) & 0xFF,
        dt.year % 100,
        dt.month,
        dt.day,
        dt.hour,
        dt.minute,
        dt.second,
    ])
    head = bytes([MAGIC, TYPE_ACK, ACK_LEN])
    return head + payload + bytes([checksum(head + payload)])


def weekday(year: int, month: int, day: int) -> int:
    """1 = 周一 … 7 = 周日（与固件 Proto_Weekday 相同：2000-01-01 为周六）。"""
    import datetime
    d = datetime.date(2000 + year % 100, month, day)
    return d.isoweekday()


def build_time_frame(dt) -> bytes:
    body = bytes([dt.year % 100, dt.month, dt.day, dt.hour, dt.minute, dt.second])
    x = 0
    for b in body:
        x ^= b
    return body + bytes([x ^ TIME_XOR])


def parse_time_frame(frame: bytes):
    """返回 (datetime, None) 或 (None, 错误码)。错误码同 ACK_INVALID / ACK_CHECKSUM。"""
    import datetime
    if len(frame) != TIME_LEN:
        return None, ACK_INVALID
    x = 0
    for b in frame[:6]:
        x ^= b
    if (x ^ TIME_XOR) != frame[6]:
        return None, ACK_CHECKSUM
    yy, mm, dd, hh, mi, ss = frame[:6]
    try:
        dt = datetime.datetime(2000 + yy % 100, mm, dd, hh, mi, ss)
    except ValueError:
        return None, ACK_INVALID
    return dt, None


class FrameParser:
    """长度定界的流式解析器：丢掉帧外噪声，按 LEN 取整帧再校验。"""

    def __init__(self):
        self.buf = bytearray()
        self.crc_errors = 0
        self.dropped = 0

    def feed(self, data: bytes):
        self.buf.extend(data)
        out = []
        while True:
            if not self.buf:
                break
            # 找到帧头；帧头前的字节全部丢弃
            if self.buf[0] != MAGIC:
                try:
                    idx = self.buf.index(MAGIC)
                except ValueError:
                    self.dropped += len(self.buf)
                    self.buf.clear()
                    break
                self.dropped += idx
                del self.buf[:idx]
            if len(self.buf) < 3:
                break
            length = self.buf[2]
            if length > MAX_FRAME - 4:
                # 长度非法：这个 A5 不像帧头，丢掉一个字节继续找
                self.crc_errors += 1
                del self.buf[0]
                continue
            total = length + 4
            if len(self.buf) < total:
                break
            frame = bytes(self.buf[:total])
            if checksum(frame[:-1]) != frame[-1]:
                self.crc_errors += 1
                del self.buf[0]
                continue
            out.append(self.decode(frame))
            del self.buf[:total]
        return [f for f in out if f is not None]

    @staticmethod
    def decode(frame: bytes):
        ftype, length = frame[1], frame[2]
        p = frame[3:3 + length]
        if ftype == TYPE_ENV and length == ENV_LEN:
            return {
                "type": "ENV",
                "flags": p[0],
                "temp": p[1] + (p[2] % 10) / 10.0,
                "humi": p[3] + (p[4] % 10) / 10.0,
                "seq": int.from_bytes(p[5:9], "little"),
            }
        if ftype == TYPE_ERR and length == ERR_LEN:
            return {
                "type": "ERR",
                "code": p[0],
                "seq": int.from_bytes(p[1:5], "little"),
            }
        if ftype == TYPE_ACK and length == ACK_LEN:
            return {
                "type": "ACK",
                "result": p[0],
                "ack_seq": int.from_bytes(p[1:3], "little"),
                "device_time": [2000 + p[3] % 100, p[4], p[5], p[6], p[7], p[8]],
            }
        return None
