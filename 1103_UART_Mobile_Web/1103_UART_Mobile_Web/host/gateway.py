#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""实验7 上位机网关：串口 -> HTTP -> 手机网页。

结构：
    串口线程   只做“读字节 + 解帧 + 更新缓存”，从不做网络 IO；
    HTTP 线程  只读缓存快照，网页每秒 GET /api/data 拿到的都是内存里的最新值；
    校时线程   收到 POST /api/sync 后先发 0xFF 探测、等设备回 ACK(INVALID)，
               再发七字节电脑时间、等 ACK(OK/失败原因)，结果写回缓存。

没有开发板时可以加 --sim 使用 device_sim.py 的模拟设备联调，页面会标注“模拟”。
"""

import argparse
import csv
import datetime
import json
import os
import queue
import socket
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "_vendor"))

import protocol as P                                    # noqa: E402

WEB_DIR = os.path.join(HERE, "web")
HISTORY_MAX = 180
STALE_MS = 7000
SYNC_TIMEOUT = 1.2
LOG_DIR = os.path.join(HERE, "logs")


# ---------------------------------------------------------------------------
# 串口抽象：真实串口与模拟器实现同一套 read/write 接口
# ---------------------------------------------------------------------------
class SimTransport:
    def __init__(self, profile="normal"):
        from device_sim import DeviceSim
        self.name = "SIM"
        self.dev = DeviceSim(profile=profile)
        self.lock = threading.Lock()
        self.opened = True

    def read(self, timeout=0.2, size=64):
        time.sleep(min(timeout, 0.05))
        with self.lock:
            self.dev.tick(time.monotonic())
            data = bytes(self.dev.tx[:size])
            del self.dev.tx[:size]
            return data

    def write(self, data):
        with self.lock:
            self.dev.handle_bytes(data, time.monotonic())

    def close(self):
        self.opened = False


class SerialTransport:
    def __init__(self, port, baud):
        import serial
        self.name = port
        self.ser = serial.Serial(port, baud, timeout=0.2, write_timeout=1.0)

    def read(self, timeout=0.2, size=256):
        return self.ser.read(size)

    def write(self, data):
        self.ser.write(data)
        self.ser.flush()

    def close(self):
        try:
            self.ser.close()
        except Exception:
            pass


# ---------------------------------------------------------------------------
# 共享状态
# ---------------------------------------------------------------------------
def _fmt_time(ts):
    if not ts:
        return None
    return datetime.datetime.fromtimestamp(ts).strftime("%Y-%m-%d %H:%M:%S")


def _fmt_ms(ts):
    if not ts:
        return None
    return datetime.datetime.fromtimestamp(ts).strftime("%H:%M:%S")


class Gateway:
    def __init__(self, args):
        self.args = args
        self.lock = threading.Lock()
        self.mode = "sim" if args.sim else "serial"
        self.transport = None
        self.online = False
        self.connected_at = None
        self.reconnects = 0
        self.last_port_error = None
        self.running = True

        self.parser = P.FrameParser()
        self.bytes_rx = 0
        self.frames = 0
        self.env_count = 0
        self.err_count = 0

        self.last_env = None          # 最近一次有效样本
        self.last_frame = None        # 最近一帧（ENV 或 ERR）
        self.history = []
        self.device_clock = None      # 设备时间（ACK 里带回）
        self.sync = {
            "state": "idle", "id": 0, "requested_at": None,
            "completed_at": None, "device_time": None, "reason": None,
        }
        self.sync_requests = 0
        self.sync_jobs = queue.Queue()
        self.acks = queue.Queue()
        self.csv_writer = None
        self.csv_file = None
        self.started_at = time.time()

        if not args.no_csv:
            os.makedirs(LOG_DIR, exist_ok=True)
            path = os.path.join(LOG_DIR, "samples.csv")
            new = not os.path.exists(path)
            self.csv_file = open(path, "a", newline="", encoding="utf-8")
            self.csv_writer = csv.writer(self.csv_file)
            if new:
                self.csv_writer.writerow(["time", "seq", "temperature", "humidity"])

    # ---------------------------------------------------------------- 串口
    def open_transport(self):
        if self.mode == "sim":
            self.transport = SimTransport(self.args.sim_profile)
            self.online = True
            self.connected_at = time.time()
            return True
        try:
            self.transport = SerialTransport(self.args.port, self.args.baud)
            if self.connected_at is not None:
                self.reconnects += 1
            self.online = True
            self.connected_at = time.time()
            self.last_port_error = None
            print("[串口] 已打开 %s @ %d" % (self.args.port, self.args.baud))
            return True
        except Exception as exc:
            self.online = False
            self.last_port_error = str(exc)
            return False

    def serial_loop(self):
        while self.running:
            if self.transport is None:
                if not self.open_transport():
                    if self.mode == "sim":
                        time.sleep(1.0)
                    else:
                        print("[串口] 打开失败：%s（3 秒后重试）" % self.last_port_error)
                        time.sleep(3.0)
                    continue
            try:
                data = self.transport.read()
            except Exception as exc:
                print("[串口] 读失败：%s（重新打开）" % exc)
                with self.lock:
                    self.online = False
                    self.last_port_error = str(exc)
                try:
                    self.transport.close()
                except Exception:
                    pass
                self.transport = None
                time.sleep(2.0)
                continue

            if not data:
                continue
            self.bytes_rx += len(data)
            for frame in self.parser.feed(data):
                self.on_frame(frame)


    def on_frame(self, frame):
        now = time.time()
        self.frames += 1
        ftype = frame["type"]
        if ftype == "ENV":
            self.env_count += 1
            sample = {
                "seq": frame["seq"],
                "temp": frame["temp"],
                "humi": frame["humi"],
                "received_at": now,
            }
            with self.lock:
                self.last_env = sample
                self.last_frame = {"kind": "ENV", "time": now}
                self.history.append({
                    "t": int(now * 1000),
                    "temp": frame["temp"],
                    "humi": frame["humi"],
                    "seq": frame["seq"],
                })
                if len(self.history) > HISTORY_MAX:
                    del self.history[:len(self.history) - HISTORY_MAX]
            if self.csv_writer:
                self.csv_writer.writerow([
                    _fmt_time(now), frame["seq"], "%.1f" % frame["temp"], "%.1f" % frame["humi"]
                ])
                self.csv_file.flush()
        elif ftype == "ERR":
            self.err_count += 1
            with self.lock:
                self.last_frame = {"kind": "ERR", "code": frame["code"],
                                   "seq": frame["seq"], "time": now}
        elif ftype == "ACK":
            dt = frame["device_time"]
            try:
                self.device_clock = datetime.datetime(*dt)
            except ValueError:
                self.device_clock = None
            self.acks.put(frame)

    # ---------------------------------------------------------------- 校时
    def request_sync(self):
        if not self.online:
            return None
        self.sync_requests += 1
        job = {"id": self.sync_requests, "requested_at": time.time()}
        with self.lock:
            self.sync = {
                "state": "pending", "id": job["id"],
                "requested_at": job["requested_at"],
                "completed_at": None, "device_time": None, "reason": None,
            }
        self.sync_jobs.put(job)
        return job["id"]

    def _drain_acks(self):
        while True:
            try:
                self.acks.get_nowait()
            except queue.Empty:
                return

    def _wait_ack(self, timeout=SYNC_TIMEOUT):
        try:
            return self.acks.get(timeout=timeout)
        except queue.Empty:
            return None

    def sync_loop(self):
        while self.running:
            job = self.sync_jobs.get()
            if job is None:
                return
            try:
                self._do_sync(job)
            except Exception as exc:
                print("[校时] 异常：%s" % exc)
                self._finish_sync("fail", None, "网关异常：%s" % exc)

    def _do_sync(self, job):
        started = time.time()
        self._drain_acks()
        try:
            self.transport.write(bytes([P.PROBE]))
        except Exception as exc:
            self._finish_sync("fail", None, "串口写入失败：%s" % exc)
            return

        ack = self._wait_ack()
        if ack is None:
            self._finish_sync("fail", None, "设备未响应 0xFF 探测")
            return
        # 探测的应答必须是 INVALID；其它结果说明设备还停在上一帧
        if ack["result"] not in (P.ACK_INVALID, P.ACK_TIMEOUT):
            print("[校时] 探测应答结果=%d，仍继续发送时间" % ack["result"])

        now = datetime.datetime.now()
        frame = P.build_time_frame(now)
        try:
            self.transport.write(frame)
        except Exception as exc:
            self._finish_sync("fail", None, "串口写入失败：%s" % exc)
            return

        ack = self._wait_ack()
        took_ms = int((time.time() - started) * 1000)
        if ack is None:
            self._finish_sync("fail", None, "设备未确认校时帧（超时）")
            return

        dt = None
        if ack["device_time"]:
            try:
                dt = datetime.datetime(*ack["device_time"])
            except ValueError:
                dt = None
        if ack["result"] == P.ACK_OK:
            self._finish_sync("ok", dt, None, took_ms)
        else:
            self._finish_sync("fail", dt, P.RESULT_TEXT.get(ack["result"], "未知错误"), took_ms)

    def _finish_sync(self, state, device_time, reason, took_ms=None):
        with self.lock:
            self.sync.update({
                "state": state,
                "completed_at": time.time(),
                "device_time": device_time.strftime("%Y-%m-%d %H:%M:%S") if device_time else None,
                "reason": reason,
                "took_ms": took_ms,
            })
        stamp = time.strftime("%H:%M:%S")
        if state == "ok":
            print("[校时 %s] 成功，开发板时间 %s（%s ms）" %
                  (stamp, self.sync["device_time"], took_ms))
        else:
            print("[校时 %s] 失败：%s" % (stamp, reason))

    # ---------------------------------------------------------------- 快照
    def snapshot(self):
        now = time.time()
        with self.lock:
            env = dict(self.last_env) if self.last_env else None
            last_frame = dict(self.last_frame) if self.last_frame else None
            history = list(self.history)
            sync = dict(self.sync)
            online = self.online
            device_clock = self.device_clock
            crc = self.parser.crc_errors
        if env:
            env["received_at_str"] = _fmt_time(env["received_at"])
            env["age_ms"] = int((now - env["received_at"]) * 1000)
            env["age_s"] = round(env["age_ms"] / 1000.0, 1)
        if last_frame:
            last_frame["age_ms"] = int((now - last_frame["time"]) * 1000)
        if last_frame and last_frame["kind"] == "ERR":
            state = "error"
            error_code = last_frame.get("code")
            error_text = P.ERR_TEXT.get(error_code, "未知错误")
        elif env is None:
            state = "stale" if online else "offline"
            error_code = None
            error_text = None
        elif env["age_ms"] > STALE_MS:
            state = "stale"
            error_code = None
            error_text = None
        elif online:
            state = "ok"
            error_code = None
            error_text = None
        else:
            state = "offline"
            error_code = None
            error_text = None

        if not online:
            state = "offline"
        if online and last_frame and last_frame["kind"] == "ERR" and last_frame["age_ms"] <= STALE_MS:
            state = "error"

        return {
            "ok": True,
            "server_time": _fmt_time(now),
            "server_ts": int(now * 1000),
            "device": {
                "mode": self.mode,
                "port": self.args.port if self.mode == "serial" else "SIM",
                "baud": self.args.baud,
                "online": online,
                "connected_at": _fmt_time(self.connected_at),
                "reconnects": self.reconnects,
                "last_error": self.last_port_error,
                "clock": device_clock.strftime("%Y-%m-%d %H:%M:%S") if device_clock else None,
            },
            "sample": env,
            "sensor_state": state,
            "sensor_error_code": error_code,
            "sensor_error_text": error_text,
            "last_frame": last_frame,
            "history": history,
            "sync": sync,
            "stats": {
                "bytes": self.bytes_rx,
                "frames": self.frames,
                "env": self.env_count,
                "err": self.err_count,
                "crc_errors": crc,
                "sync_requests": self.sync_requests,
                "uptime_s": int(now - self.started_at),
            },
        }


# ---------------------------------------------------------------------------
# HTTP
# ---------------------------------------------------------------------------
class Handler(BaseHTTPRequestHandler):
    server_version = "Lab7Gateway/1.0"

    def log_message(self, fmt, *args):
        if args and str(args[0]).startswith("5"):
            print("[HTTP] " + fmt % args)

    def _send(self, code, body, ctype="application/json; charset=utf-8"):
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(body)

    def _json(self, code, obj):
        self._send(code, json.dumps(obj, ensure_ascii=False))

    def do_GET(self):
        gw = self.server.gateway
        path = self.path.split("?")[0]
        if path == "/api/data":
            self._json(200, gw.snapshot())
            return
        if path == "/api/health":
            self._json(200, {"ok": True, "online": gw.online})
            return
        if path in ("/", "/index.html"):
            self._file(os.path.join(WEB_DIR, "index.html"))
            return
        if path.startswith("/static/"):
            name = os.path.basename(path)
            self._file(os.path.join(WEB_DIR, name))
            return
        self._json(404, {"ok": False, "error": "not found"})

    def _file(self, path):
        if not os.path.isfile(path):
            self._json(404, {"ok": False, "error": "missing"})
            return
        ext = os.path.splitext(path)[1].lower()
        ctype = {
            ".html": "text/html; charset=utf-8",
            ".css": "text/css; charset=utf-8",
            ".js": "application/javascript; charset=utf-8",
            ".png": "image/png",
            ".svg": "image/svg+xml",
            ".ico": "image/x-icon",
        }.get(ext, "application/octet-stream")
        with open(path, "rb") as fh:
            self._send(200, fh.read(), ctype)

    def do_POST(self):
        gw = self.server.gateway
        path = self.path.split("?")[0]
        if path != "/api/sync":
            self._json(404, {"ok": False, "error": "not found"})
            return
        if not gw.online:
            self._json(503, {"ok": False, "accepted": False,
                             "error": "device_offline",
                             "message": "开发板未连接，无法校时"})
            return
        job_id = gw.request_sync()
        if job_id is None:
            self._json(503, {"ok": False, "accepted": False,
                             "error": "device_offline"})
            return
        self._json(202, {"ok": True, "accepted": True, "id": job_id,
                         "message": "已排队，等待开发板确认"})

    def do_OPTIONS(self):
        self._send(204, b"")


def local_ips():
    ips = set()
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ips.add(s.getsockname()[0])
        s.close()
    except Exception:
        pass
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            ip = info[4][0]
            if not ip.startswith("127."):
                ips.add(ip)
    except Exception:
        pass
    return sorted(ips)


def main():
    ap = argparse.ArgumentParser(description="实验7 串口上报 -> 手机网页 网关")
    ap.add_argument("--port", help="串口名，例如 COM5")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--http-port", type=int, default=8765)
    ap.add_argument("--host", default="0.0.0.0")
    ap.add_argument("--sim", action="store_true", help="无硬件，使用模拟设备")
    ap.add_argument("--sim-profile", default="normal",
                    choices=["normal", "faulty", "dead", "checksum", "failing", "silent", "stops"])
    ap.add_argument("--no-csv", action="store_true", help="不写 logs/samples.csv")
    ap.add_argument("--list", action="store_true", help="列出本机串口后退出")
    args = ap.parse_args()

    if args.list:
        sys.path.insert(0, os.path.join(HERE, "_vendor"))
        import serial.tools.list_ports
        ports = list(serial.tools.list_ports.comports())
        if not ports:
            print("没有找到串口设备")
        for p in ports:
            print("%s\t%s" % (p.device, p.description))
        return 0

    if not args.sim and not args.port:
        ap.error("需要 --port COMx，或者加 --sim 使用模拟设备")
    if args.sim:
        args.port = None

    gw = Gateway(args)
    server = ThreadingHTTPServer((args.host, args.http_port), Handler)
    server.gateway = gw
    server.daemon_threads = True

    for target in (gw.serial_loop, gw.sync_loop):
        threading.Thread(target=target, daemon=True).start()
    threading.Thread(target=server.serve_forever, daemon=True).start()

    print("=" * 62)
    print("实验7 上位机网关已启动")
    if args.sim:
        print("模式    ：模拟设备（%s），没有使用真实串口" % args.sim_profile)
    else:
        print("串口    ：%s @ %d 8N1" % (args.port, args.baud))
    print("本机访问：http://127.0.0.1:%d" % args.http_port)
    for ip in local_ips():
        print("手机访问：http://%s:%d" % (ip, args.http_port))
    print("提示    ：手机与电脑要在同一局域网/热点；Windows 防火墙需放行本程序")
    print("=" * 62)

    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        print("\n正在退出…")
    finally:
        gw.running = False
        gw.sync_jobs.put(None)
        try:
            if gw.transport:
                gw.transport.close()
        except Exception:
            pass
        if gw.csv_file:
            gw.csv_file.close()
        server.shutdown()
    return 0


if __name__ == "__main__":
    sys.exit(main())
