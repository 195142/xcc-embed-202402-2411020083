#!/usr/bin/env python3
"""USB serial to phone dashboard bridge for the STM32F407 Experiment 4."""

from __future__ import annotations

import argparse
import json
import threading
import time
from collections import deque
from datetime import datetime
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from typing import Any

try:
    import serial
    from serial.tools import list_ports
except ImportError:  # Keep the help page and protocol unit tests usable without pyserial.
    serial = None
    list_ports = None


ROOT = Path(__file__).resolve().parent
BAUD = 115200
HTTP_PORT = 8765
SAMPLE_STALE_SECONDS = 7.0
HISTORY_LIMIT = 180
MAX_LINE_BYTES = 128


def parse_board_line(line: str) -> dict[str, Any] | None:
    """Parse only complete, validated protocol lines emitted by the board."""
    fields = [part.strip() for part in line.strip().split(",")]
    if len(fields) == 5 and fields[0] == "ENV" and fields[4] == "OK":
        try:
            seq = int(fields[1])
            temp = float(fields[2])
            humidity = float(fields[3])
        except ValueError:
            return None
        if not (0 <= seq <= 255 and 0 <= temp <= 80 and 0 <= humidity <= 100):
            return None
        return {"type": "ENV", "seq": seq, "temperature": temp, "humidity": humidity}
    if len(fields) == 3 and fields[0] == "ERR" and fields[1] == "DHT11":
        try:
            code = int(fields[2])
        except ValueError:
            return None
        return {"type": "ERR", "sensor": "DHT11", "code": code}
    if len(fields) == 2 and fields[0] in ("ACK", "TIME"):
        return {"type": fields[0], "value": fields[1]}
    return None


class Bridge:
    def __init__(self, port: str, baud: int = BAUD) -> None:
        self.port = port
        self.baud = baud
        self.lock = threading.RLock()
        self.stop = threading.Event()
        self.serial_thread: threading.Thread | None = None
        self._port_open = False
        self._last_valid_monotonic: float | None = None
        self._last_received: str | None = None
        self._temperature: float | None = None
        self._humidity: float | None = None
        self._seq: int | None = None
        self._sensor_status = "waiting"
        self._sensor_error: str | None = None
        self._history: deque[dict[str, Any]] = deque(maxlen=HISTORY_LIMIT)
        self._last_ack: str | None = None
        self._sync_status = "idle"
        self._sync_message = "尚未校时"
        self._sync_requested = False
        self._time_events: deque[str] = deque()

    def start(self) -> None:
        if serial is None:
            raise RuntimeError("缺少 pyserial，请先运行 python -m pip install -r requirements.txt")
        self.serial_thread = threading.Thread(target=self._serial_worker, name="serial-bridge", daemon=True)
        self.serial_thread.start()

    def close(self) -> None:
        self.stop.set()
        if self.serial_thread:
            self.serial_thread.join(timeout=2)

    def status(self) -> dict[str, Any]:
        with self.lock:
            now = time.monotonic()
            fresh = self._last_valid_monotonic is not None and now - self._last_valid_monotonic <= SAMPLE_STALE_SECONDS
            return {
                "connected": self._port_open,
                "stale": not fresh,
                "sensor_status": self._sensor_status,
                "sensor_error": self._sensor_error,
                "temperature": self._temperature,
                "humidity": self._humidity,
                "seq": self._seq,
                "received_at": self._last_received,
                "age_seconds": None if self._last_valid_monotonic is None else round(now - self._last_valid_monotonic, 1),
                "history": list(self._history),
                "port": self.port,
                "baud": self.baud,
                "sync_status": self._sync_status,
                "sync_message": self._sync_message,
                "last_ack": self._last_ack,
                "server_time": datetime.now().astimezone().isoformat(timespec="seconds"),
            }

    def request_sync(self) -> tuple[bool, str]:
        with self.lock:
            if not self._port_open:
                return False, "串口未连接，不能安排校时"
            if self._sync_requested or self._sync_status == "pending":
                return False, "校时请求正在处理"
            self._sync_requested = True
            self._sync_status = "pending"
            self._sync_message = "请求已排队，等待设备确认"
            return True, self._sync_message

    def _set_connected(self, value: bool) -> None:
        with self.lock:
            self._port_open = value
            if value and self._sync_status != "pending":
                # Align the board's software clock with this PC each time the
                # serial bridge opens (including after a USB reset/reconnect).
                self._sync_status = "pending"
                self._sync_message = "串口已连接，正在同步电脑本地时间"
                self._sync_requested = True
            if not value and self._sync_status == "pending":
                self._sync_status = "error"
                self._sync_message = "串口断开，校时未确认"
                self._sync_requested = False

    def _accept_line(self, raw: bytes) -> None:
        try:
            text = raw.decode("ascii", errors="strict").strip()
        except UnicodeDecodeError:
            return
        message = parse_board_line(text)
        if message is None:
            return
        now = datetime.now().astimezone().isoformat(timespec="seconds")
        with self.lock:
            kind = message["type"]
            if kind == "ENV":
                seq = message["seq"]
                wrapped = self._seq is not None and self._seq >= 240 and seq <= 15
                if self._seq is not None and seq < self._seq and self._seq - seq > 32 and not wrapped:
                    # A restarted board resets its 8-bit sample sequence; discard old history.
                    self._history.clear()
                self._seq = seq
                self._temperature = message["temperature"]
                self._humidity = message["humidity"]
                self._sensor_status = "ok"
                self._sensor_error = None
                self._last_valid_monotonic = time.monotonic()
                self._last_received = now
                self._history.append({"time": now, "temperature": self._temperature, "humidity": self._humidity})
            elif kind == "ERR":
                self._sensor_status = "error"
                self._sensor_error = f"DHT11 错误码 {message['code']}"
            elif kind == "ACK":
                self._last_ack = message["value"]
            elif kind == "TIME":
                self._time_events.append(message["value"])

    def _serial_worker(self) -> None:
        while not self.stop.is_set():
            connection = None
            try:
                connection = serial.Serial(self.port, self.baud, timeout=0.1, write_timeout=1)
                self._set_connected(True)
                line = bytearray()
                while not self.stop.is_set() and connection.is_open:
                    with self.lock:
                        do_sync = self._sync_requested
                        if do_sync:
                            self._sync_requested = False
                            self._time_events.clear()
                    if do_sync:
                        self._perform_sync(connection, line)
                    chunk = connection.read(64)
                    if not chunk:
                        continue
                    for byte in chunk:
                        if byte == 10:
                            self._accept_line(bytes(line))
                            line.clear()
                        elif byte != 13:
                            if len(line) < MAX_LINE_BYTES:
                                line.append(byte)
                            else:
                                line.clear()
            except (OSError, serial.SerialException if serial else OSError) as exc:
                self._set_connected(False)
                with self.lock:
                    self._sync_message = f"串口未连接：{exc}"
                if not self.stop.wait(2):
                    continue
            finally:
                if connection is not None:
                    try:
                        connection.close()
                    except OSError:
                        pass
                self._set_connected(False)

    def _perform_sync(self, connection: Any, line: bytearray) -> None:
        deadline = time.monotonic() + 3.0
        try:
            # The board groups all incoming bytes into fixed seven-byte frames.
            # An all-FF probe completes any partial frame; its INVALID reply is expected.
            connection.write(bytes([0xFF] * 7))
            probe_ok = self._wait_time_result(connection, line, deadline, expected="INVALID")
            if not probe_ok:
                raise TimeoutError("探测包未在3秒内收到 TIME,INVALID")
            current = datetime.now()
            date_packet = bytes((current.year % 100, current.month, current.day,
                                 current.isoweekday(), current.hour, current.minute, current.second))
            connection.write(date_packet)
            if not self._wait_time_result(connection, line, deadline, expected="OK"):
                raise TimeoutError("实际日期包未收到 TIME,OK")
            with self.lock:
                self._sync_status = "success"
                self._sync_message = "设备已返回 TIME,OK，校时成功"
        except (OSError, TimeoutError) as exc:
            with self.lock:
                self._sync_status = "error"
                self._sync_message = str(exc)

    def _wait_time_result(self, connection: Any, line: bytearray, deadline: float, expected: str) -> bool:
        while time.monotonic() < deadline and not self.stop.is_set():
            with self.lock:
                while self._time_events:
                    result = self._time_events.popleft()
                    if result == expected:
                        return True
                    # TIME,INVALID for the probe is expected before the actual packet.
                    if result == "OK" or result == "INVALID":
                        return False
            chunk = connection.read(64)
            for byte in chunk:
                if byte == 10:
                    self._accept_line(bytes(line))
                    line.clear()
                elif byte != 13 and len(line) < MAX_LINE_BYTES:
                    line.append(byte)
        return False


class Handler(BaseHTTPRequestHandler):
    bridge: Bridge

    def log_message(self, fmt: str, *args: Any) -> None:
        print(f"[{self.log_date_time_string()}] {fmt % args}")

    def _send(self, status: int, body: bytes, content_type: str) -> None:
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self) -> None:
        if self.path == "/":
            self._send(200, (ROOT / "index.html").read_bytes(), "text/html; charset=utf-8")
        elif self.path == "/api/data":
            body = json.dumps(self.bridge.status(), ensure_ascii=False).encode("utf-8")
            self._send(200, body, "application/json; charset=utf-8")
        else:
            self._send(404, b"Not Found", "text/plain; charset=utf-8")

    def do_POST(self) -> None:
        if self.path != "/api/sync":
            self._send(404, b"Not Found", "text/plain; charset=utf-8")
            return
        accepted, message = self.bridge.request_sync()
        status = 202 if accepted else (503 if not self.bridge.status()["connected"] else 409)
        body = json.dumps({"accepted": accepted, "message": message}, ensure_ascii=False).encode("utf-8")
        self._send(status, body, "application/json; charset=utf-8")


def available_ports() -> None:
    if list_ports is None:
        raise SystemExit("pyserial 未安装：python -m pip install -r requirements.txt")
    ports = list(list_ports.comports())
    if not ports:
        print("未检测到串口设备")
    for port in ports:
        print(f"{port.device}: {port.description}")


def main() -> None:
    parser = argparse.ArgumentParser(description="STM32F407 串口温湿度网页服务")
    parser.add_argument("--port", help="USB串口，例如 COM5；不传则只列出可用串口")
    parser.add_argument("--http-port", type=int, default=HTTP_PORT)
    parser.add_argument("--list", action="store_true", help="列出可用串口")
    args = parser.parse_args()
    if args.list or not args.port:
        available_ports()
        if args.list or not args.port:
            return

    bridge = Bridge(args.port)
    bridge.start()
    Handler.bridge = bridge
    server = ThreadingHTTPServer(("0.0.0.0", args.http_port), Handler)
    print(f"HTTP服务监听 0.0.0.0:{args.http_port}；本机访问 http://127.0.0.1:{args.http_port}/")
    print("手机请访问本机当前 Wi-Fi/热点 IPv4 地址，并确保手机和电脑处于同一网络。")
    try:
        server.serve_forever(poll_interval=0.25)
    except KeyboardInterrupt:
        print("停止服务")
    finally:
        server.server_close()
        bridge.close()


if __name__ == "__main__":
    main()
