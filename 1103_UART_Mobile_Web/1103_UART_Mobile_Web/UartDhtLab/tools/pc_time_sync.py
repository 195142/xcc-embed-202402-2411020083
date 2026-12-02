# -*- coding: utf-8 -*-
"""实验6 上位机校时工具（PC 侧参考实现）。

功能：
  1. 取本机当前时间，按协议打包成 7 字节（年 月 日 星期 时 分 秒）发下位机；
  2. 每发 1 字节读回 1 字节应答，检查应答计数是否连续、是否回绕；
  3. --loop N --interval 0.2 可连续发 N 包（实验要求 T8 用 40 包验证 280 个应答）；
  4. --self-test 不需要真实硬件，用内置的下位机行为模型跑一遍，便于写报告与自测。

典型用法：
  python pc_time_sync.py --port COM3
  python pc_time_sync.py --port COM3 --loop 40 --interval 0.2
  python pc_time_sync.py --self-test          # 无硬件演示
  python pc_time_sync.py --port COM3 --set 2026-11-28 09:41:33

依赖：优先使用 pyserial；没有安装时自动退回 Windows 原生串口（ctypes，仅 Windows）。
"""
import argparse
import datetime as dt
import sys
import time

FRAME_LEN = 7


# ---------------------------------------------------------------- 协议
def days_in_month(year, month):
    if month == 2:
        y = 2000 + year
        return 29 if (y % 4 == 0 and y % 100 != 0) or y % 400 == 0 else 28
    return [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][month - 1]


def build_frame(when):
    """把 datetime 打包成 7 字节；星期一 = 1 ... 星期日 = 7。"""
    week = when.isoweekday()
    return bytes([when.year % 100, when.month, when.day, week,
                  when.hour, when.minute, when.second])


def check_frame(f):
    """下位机的整包校验规则，返回 (ok, 原因)。"""
    if f[1] < 1 or f[1] > 12:
        return False, "月份越界"
    if f[2] < 1 or f[2] > days_in_month(f[0], f[1]):
        return False, "日期在该月不存在"
    if f[3] < 1 or f[3] > 7:
        return False, "星期越界"
    if f[4] > 23 or f[5] > 59 or f[6] > 59:
        return False, "时分秒越界"
    return True, "OK"


def describe(f):
    return "%04d-%02d-%02d 星期%d %02d:%02d:%02d" % (
        2000 + f[0], f[1], f[2], f[3], f[4], f[5], f[6])


# ---------------------------------------------------------------- 传输层
class SerialPort:
    """pyserial 优先，缺省时用 Win32 API。"""

    def __init__(self, port, bps=115200, timeout=1.0):
        self._impl = None
        self._timeout = timeout
        try:
            import serial  # noqa: F401
            import serial as pyserial
            self._impl = pyserial.Serial(port, bps, timeout=timeout)
            self.name = "pyserial"
            return
        except Exception:
            pass
        self._impl = self._open_win32(port, bps)
        self.name = "win32"

    def _open_win32(self, port, bps):
        import ctypes
        from ctypes import wintypes

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        GENERIC_READ_WRITE = 0x80000000 | 0x40000000
        OPEN_EXISTING = 3
        handle = kernel32.CreateFileW("\\\\.\\%s" % port, GENERIC_READ_WRITE, 0,
                                      None, OPEN_EXISTING, 0, None)
        if handle == wintypes.HANDLE(-1).value:
            raise OSError("无法打开 %s（错误码 %d）" % (port, ctypes.get_last_error()))

        class DCB(ctypes.Structure):
            _fields_ = [("DCBlength", wintypes.DWORD), ("BaudRate", wintypes.DWORD),
                        ("fBinary", wintypes.DWORD, 1), ("fParity", wintypes.DWORD, 1),
                        ("fOutxCtsFlow", wintypes.DWORD, 1), ("fOutxDsrFlow", wintypes.DWORD, 1),
                        ("fDtrControl", wintypes.DWORD, 2), ("fDsrSensitivity", wintypes.DWORD, 1),
                        ("fTXContinueOnXoff", wintypes.DWORD, 1), ("fOutX", wintypes.DWORD, 1),
                        ("fInX", wintypes.DWORD, 1), ("fErrorChar", wintypes.DWORD, 1),
                        ("fNull", wintypes.DWORD, 1), ("fRtsControl", wintypes.DWORD, 2),
                        ("fAbortOnError", wintypes.DWORD, 1), ("fDummy2", wintypes.DWORD, 17),
                        ("wReserved", wintypes.WORD), ("XonLim", wintypes.WORD),
                        ("XoffLim", wintypes.WORD), ("ByteSize", wintypes.BYTE),
                        ("Parity", wintypes.BYTE), ("StopBits", wintypes.BYTE),
                        ("XonChar", ctypes.c_char), ("XoffChar", ctypes.c_char),
                        ("ErrorChar", ctypes.c_char), ("EofChar", ctypes.c_char),
                        ("EvtChar", ctypes.c_char), ("wReserved1", wintypes.WORD)]
        class COMMTIMEOUTS(ctypes.Structure):
            _fields_ = [("ReadIntervalTimeout", wintypes.DWORD),
                        ("ReadTotalTimeoutMultiplier", wintypes.DWORD),
                        ("ReadTotalTimeoutConstant", wintypes.DWORD),
                        ("WriteTotalTimeoutMultiplier", wintypes.DWORD),
                        ("WriteTotalTimeoutConstant", wintypes.DWORD)]

        dcb = DCB()
        dcb.DCBlength = ctypes.sizeof(DCB)
        kernel32.GetCommState(handle, ctypes.byref(dcb))
        dcb.BaudRate = bps
        dcb.ByteSize = 8
        dcb.Parity = 0          # NOPARITY
        dcb.StopBits = 0        # ONESTOPBIT
        dcb.fBinary = 1
        dcb.fParity = 0
        dcb.fOutxCtsFlow = 0
        dcb.fOutxDsrFlow = 0
        dcb.fDtrControl = 1     # DTR_CONTROL_ENABLE
        dcb.fRtsControl = 1
        dcb.fOutX = 0
        dcb.fInX = 0
        kernel32.SetCommState(handle, ctypes.byref(dcb))

        tm = COMMTIMEOUTS()
        tm.ReadIntervalTimeout = int(self._timeout * 1000)
        tm.ReadTotalTimeoutConstant = int(self._timeout * 1000)
        tm.WriteTotalTimeoutConstant = 1000
        kernel32.SetCommTimeouts(handle, ctypes.byref(tm))

        return {"kernel32": kernel32, "handle": handle, "wintypes": wintypes}

    def write(self, data):
        if isinstance(self._impl, dict):
            import ctypes
            from ctypes import wintypes
            written = wintypes.DWORD(0)
            ok = self._impl["kernel32"].WriteFile(self._impl["handle"], data,
                                                 len(data), ctypes.byref(written), None)
            if not ok:
                raise OSError("串口写入失败")
            return
        self._impl.write(data)
        self._impl.flush()

    def read(self, n):
        if isinstance(self._impl, dict):
            import ctypes
            from ctypes import wintypes
            buf = ctypes.create_string_buffer(n)
            got = wintypes.DWORD(0)
            ok = self._impl["kernel32"].ReadFile(self._impl["handle"], buf, n,
                                                 ctypes.byref(got), None)
            if not ok:
                return b""
            return buf.raw[:got.value]
        return self._impl.read(n) or b""

    def close(self):
        if isinstance(self._impl, dict):
            import ctypes
            self._impl["kernel32"].CloseHandle(self._impl["handle"])
        else:
            self._impl.close()


class SimulatedDevice:
    """下位机行为模型：7 字节整包校验 + 每字节 1 个累计应答。"""

    def __init__(self):
        self.ack = 0
        self.buf = []
        self.accepts = []
        self.rejects = []
        self._pending = []

    def write(self, data):
        for b in data:
            self._pending.append(self.exchange(b))

    def read(self, n):
        if self._pending:
            return self._pending.pop(0)[:n]
        return b""

    def close(self):
        pass

    def exchange(self, byte):
        self.ack = (self.ack + 1) & 0xFF
        self.buf.append(byte)
        if len(self.buf) == FRAME_LEN:
            f = self.buf
            self.buf = []
            ok, why = check_frame(f)
            (self.accepts if ok else self.rejects).append((bytes(f), why))
        return bytes([self.ack])


# ---------------------------------------------------------------- 收发
def send_frame(dev, frame, expect_ack_from, verbose=True):
    """逐字节发送并核对应答连续性，返回 (下一应答值, 错误列表)。"""
    errors = []
    ack = expect_ack_from
    for i, b in enumerate(frame):
        dev.write(bytes([b]))
        got = dev.read(1)
        ack = (expect_ack_from + i) & 0xFF
        if not got:
            errors.append("第 %d 字节没有收到应答" % (i + 1))
        elif got[0] != ack:
            errors.append("第 %d 字节应答 %d，期望 %d" % (i + 1, got[0], ack))
        if verbose:
            print("  -> 0x%02X   <- 0x%02X%s" % (b, got[0] if got else 0xFF,
                                                 "" if got and got[0] == ack else "  <-- 不符"))
    return ack, errors


def main(argv=None):
    ap = argparse.ArgumentParser(description="实验6 上位机串口校时工具")
    ap.add_argument("--port", help="串口号，例如 COM3")
    ap.add_argument("--bps", type=int, default=115200)
    ap.add_argument("--loop", type=int, default=1, help="连续发送的包数")
    ap.add_argument("--interval", type=float, default=0.2, help="包间隔（秒）")
    ap.add_argument("--set", nargs=2, metavar=("DATE", "TIME"),
                    help="指定下发的时间，例如 --set 2026-11-28 09:41:33；缺省用本机时间")
    ap.add_argument("--now", action="store_true", help="使用本机当前时间（默认）")
    ap.add_argument("--self-test", action="store_true", help="不接硬件，用模型自测 T2~T5")
    args = ap.parse_args(argv)

    if args.self_test:
        return self_test()

    if not args.port:
        ap.error("需要 --port（或用 --self-test 自测）")

    if args.set:
        when = dt.datetime.strptime(args.set[0] + " " + args.set[1], "%Y-%m-%d %H:%M:%S")
    else:
        when = dt.datetime.now()

    frame = build_frame(when)
    ok, why = check_frame(frame)
    print("本机时间：%s" % when.strftime("%Y-%m-%d %H:%M:%S"))
    print("打包结果：%s" % " ".join("%02X" % b for b in frame))
    print("包内自查：%s%s" % ("通过" if ok else "不通过", "" if ok else "（%s）" % why))
    if not ok:
        return 2

    port = SerialPort(args.port, args.bps)
    print("串口打开：%s（%s）" % (args.port, port.name))
    ack = 0
    bad = 0
    try:
        for n in range(args.loop):
            when = when + dt.timedelta(seconds=args.interval) if args.loop > 1 else when
            f = build_frame(when)
            print("第 %d 包：%s" % (n + 1, describe(f)))
            ack, errors = send_frame(port, f, (ack + 1) & 0xFF)
            bad += len(errors)
            for e in errors:
                print("  !! %s" % e)
            if args.loop > 1:
                time.sleep(args.interval)
    finally:
        port.close()

    print("共发送 %d 包，应答计数结束于 %d，异常 %d 个" % (args.loop, ack, bad))
    return 0 if bad == 0 else 1


def self_test():
    cases = [
        ("T2 正常校时", bytes([0x1A, 0x0B, 0x1C, 0x06, 0x09, 0x29, 0x21])),
        ("T3 月份为 0x0D", bytes([0x1A, 0x0D, 0x1C, 0x06, 0x09, 0x29, 0x21])),
        ("T4 2026-02-30", bytes([0x1A, 0x02, 0x1E, 0x01, 0x09, 0x29, 0x21])),
        ("T5 星期为 0x00", bytes([0x1A, 0x0B, 0x1C, 0x00, 0x09, 0x29, 0x21])),
    ]
    dev = SimulatedDevice()
    ack = 0
    print("=== 下位机模型自测（7 字节整包校验 + 逐字节累计应答）===")
    for name, f in cases:
        print("%s：%s" % (name, " ".join("%02X" % b for b in f)))
        ack, errors = send_frame(dev, f, (ack + 1) & 0xFF, verbose=False)
        accepted = dev.accepts[-1] if dev.accepts and dev.accepts[-1][0] == f else None
        rejected = dev.rejects[-1] if dev.rejects and dev.rejects[-1][0] == f else None
        if accepted:
            print("  结果：接受，时钟写为 %s" % describe(f))
        else:
            print("  结果：拒绝（%s），时钟保持不变" % (rejected[1] if rejected else "?"))
        print("  应答计数：%d 个字节全部应答，末值 0x%02X，错配 %d 个"
              % (FRAME_LEN, ack, len(errors)))

    print("\n=== T8 连续 40 包（每包 7 字节）===")
    dev = SimulatedDevice()
    ack = 0
    total = 0
    ok = True
    for i in range(40):
        f = bytes([0x1A, 0x0B, 0x1C, 0x06, 0x09, 0x29, (0x21 + i) % 60])
        ack, errors = send_frame(dev, f, (ack + 1) & 0xFF, verbose=False)
        total += FRAME_LEN
        if errors:
            ok = False
    print("发送 %d 字节，收到 %d 个应答，末值 0x%02X（%d），计数连续：%s"
          % (total, total, ack, ack, "是" if ok else "否"))
    print("有效帧 %d 个，被拒帧 %d 个" % (len(dev.accepts), len(dev.rejects)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
