#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""网关集成测试：模拟设备 + 真实 HTTP 接口（uhttp 用标准库）。"""

import argparse
import json
import os
import sys
import threading
import time
import unittest
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import gateway as G  # noqa: E402
import protocol as P  # noqa: E402


class Harness:
    def __init__(self, profile="normal"):
        self.args = argparse.Namespace(
            sim=True, sim_profile=profile, port=None, baud=115200,
            http_port=0, host="127.0.0.1", no_csv=True,
        )
        self.gw = G.Gateway(self.args)
        self.server = G.ThreadingHTTPServer(("127.0.0.1", 0), G.Handler)
        self.server.gateway = self.gw
        self.server.daemon_threads = True
        self.port = self.server.server_address[1]
        threading.Thread(target=self.gw.serial_loop, daemon=True).start()
        threading.Thread(target=self.gw.sync_loop, daemon=True).start()
        threading.Thread(target=self.server.serve_forever, daemon=True).start()

    def url(self, path):
        return "http://127.0.0.1:%d%s" % (self.port, path)

    def get(self):
        with urllib.request.urlopen(self.url("/api/data"), timeout=3) as r:
            return json.load(r)

    def post_sync(self):
        req = urllib.request.Request(self.url("/api/sync"), method="POST")
        try:
            with urllib.request.urlopen(req, timeout=3) as r:
                return r.status, json.load(r)
        except urllib.error.HTTPError as exc:
            return exc.code, json.load(exc)

    def wait(self, pred, timeout=8.0, step=0.15):
        end = time.time() + timeout
        while time.time() < end:
            data = self.get()
            if pred(data):
                return data
            time.sleep(step)
        raise AssertionError("等待条件超时：%r" % (self.get(),))

    def close(self):
        self.gw.running = False
        self.gw.sync_jobs.put(None)
        self.server.shutdown()
        try:
            if self.gw.transport:
                self.gw.transport.close()
        except Exception:
            pass


class TestGateway(unittest.TestCase):
    def setUp(self):
        self.h = Harness("normal")
        self.addCleanup(self.h.close)

    def test_sample_and_history(self):
        data = self.h.wait(lambda d: d["sample"] is not None, 6)
        self.assertEqual(data["sensor_state"], "ok")
        self.assertGreaterEqual(data["sample"]["temp"], 0)
        self.assertGreaterEqual(len(data["history"]), 1)
        self.assertTrue(data["device"]["online"])
        self.assertEqual(data["device"]["mode"], "sim")

    def test_sync_roundtrip(self):
        self.h.wait(lambda d: d["sample"] is not None, 6)
        code, body = self.h.post_sync()
        self.assertEqual(code, 202)
        self.assertTrue(body["accepted"])
        data = self.h.wait(lambda d: d["sync"]["state"] in ("ok", "fail"), 6)
        self.assertEqual(data["sync"]["state"], "ok", data["sync"])
        self.assertIsNotNone(data["sync"]["device_time"])
        self.assertEqual(data["device"]["clock"], data["sync"]["device_time"])

    def test_sync_offline_returns_503(self):
        self.h.wait(lambda d: d["sample"] is not None, 6)
        self.h.gw.online = False
        code, body = self.h.post_sync()
        self.assertEqual(code, 503)
        self.assertFalse(body["accepted"])
        self.h.gw.online = True

    def test_history_capped_at_180(self):
        for i in range(250):
            self.h.gw.on_frame({"type": "ENV", "flags": 1, "temp": 20.0,
                                "humi": 50.0, "seq": i})
        data = self.h.get()
        self.assertEqual(len(data["history"]), 180)
        self.assertEqual(data["history"][-1]["seq"], 249)


class TestFaults(unittest.TestCase):
    def test_sensor_error_keeps_last_value(self):
        h = Harness("failing")
        self.addCleanup(h.close)
        data = h.wait(lambda d: d["sensor_state"] == "error", 14)
        self.assertIsNotNone(data["sample"], "失败时仍应保留上次有效样本")
        self.assertEqual(data["sensor_error_text"], "脉宽异常")
        self.assertGreater(data["sample"]["age_ms"], 0)

    def test_stale_after_7s(self):
        h = Harness("stops")
        self.addCleanup(h.close)
        # 刚启动时既没有样本也处于 stale，必须先等到有样本、再等它过期
        data = h.wait(lambda d: d["sensor_state"] == "stale"
                      and d["sample"] is not None
                      and d["sample"]["age_ms"] > 7000, 25)
        self.assertIsNotNone(data["sample"])
        self.assertGreater(data["sample"]["age_ms"], 7000)


if __name__ == "__main__":
    unittest.main(verbosity=2)
