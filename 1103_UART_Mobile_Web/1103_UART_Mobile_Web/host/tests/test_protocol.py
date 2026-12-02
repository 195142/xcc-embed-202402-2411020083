#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""协议单元测试：与固件 protocol.c 的规则逐条对齐。"""

import datetime
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))

import protocol as P  # noqa: E402


class TestFrames(unittest.TestCase):
    def test_env_roundtrip(self):
        frame = P.build_env(23, 4, 63, 0, 1490)
        self.assertEqual(len(frame), 13)
        self.assertEqual(frame[0], P.MAGIC)
        self.assertEqual(frame[1], P.TYPE_ENV)
        self.assertEqual(frame[2], P.ENV_LEN)
        self.assertEqual(frame[-1], P.checksum(frame[:-1]))
        parsed = P.FrameParser().feed(frame)
        self.assertEqual(len(parsed), 1)
        self.assertEqual(parsed[0]["temp"], 23.4)
        self.assertEqual(parsed[0]["humi"], 63.0)
        self.assertEqual(parsed[0]["seq"], 1490)
        self.assertEqual(parsed[0]["flags"], 1)

    def test_err_roundtrip(self):
        parsed = P.FrameParser().feed(P.build_err(P.ERR_PULSE, 7))
        self.assertEqual(parsed[0]["code"], P.ERR_PULSE)
        self.assertEqual(parsed[0]["seq"], 7)

    def test_ack_roundtrip(self):
        dt = datetime.datetime(2026, 12, 1, 16, 20, 30)
        parsed = P.FrameParser().feed(P.build_ack(P.ACK_OK, 9, dt))
        self.assertEqual(parsed[0]["result"], P.ACK_OK)
        self.assertEqual(parsed[0]["ack_seq"], 9)
        self.assertEqual(parsed[0]["device_time"], [2026, 12, 1, 16, 20, 30])

    def test_parser_skips_noise_and_splits(self):
        good = P.build_env(20, 1, 50, 5, 3)
        stream = b"\x00\x11\x22\xa5" + good
        parser = P.FrameParser()
        out = []
        for i in range(0, len(stream), 3):
            out += parser.feed(stream[i:i + 3])
        self.assertEqual(len(out), 1)
        self.assertEqual(out[0]["seq"], 3)

    def test_bad_checksum_rejected_then_resync(self):
        bad = bytearray(P.build_env(21, 0, 55, 0, 1))
        bad[-1] ^= 0xFF
        good = P.build_env(22, 0, 56, 0, 2)
        parser = P.FrameParser()
        out = parser.feed(bytes(bad) + good)
        self.assertEqual([f["seq"] for f in out], [2])
        self.assertGreaterEqual(parser.crc_errors, 1)

    def test_length_field_bounds(self):
        # LEN=200 超过最大帧长，应丢弃这个 A5 后继续找帧头
        junk = bytes([P.MAGIC, P.TYPE_ENV, 200]) + b"\x00" * 8
        good = P.build_env(23, 0, 60, 0, 5)
        out = P.FrameParser().feed(junk + good)
        self.assertEqual([f["seq"] for f in out], [5])


class TestTimeFrame(unittest.TestCase):
    def test_roundtrip(self):
        dt = datetime.datetime(2026, 12, 1, 16, 30, 45)
        frame = P.build_time_frame(dt)
        self.assertEqual(len(frame), P.TIME_LEN)
        parsed, err = P.parse_time_frame(frame)
        self.assertIsNone(err)
        self.assertEqual(parsed, dt)

    def test_bad_checksum(self):
        frame = bytearray(P.build_time_frame(datetime.datetime(2026, 1, 2, 3, 4, 5)))
        frame[-1] ^= 1
        parsed, err = P.parse_time_frame(bytes(frame))
        self.assertIsNone(parsed)
        self.assertEqual(err, P.ACK_CHECKSUM)

    def test_invalid_date(self):
        # 2026-02-30 字段本身在 1..31 内，必须靠日期合法性拒绝
        body = bytes([26, 2, 30, 10, 0, 0])
        x = 0
        for b in body:
            x ^= b
        frame = body + bytes([x ^ P.TIME_XOR])
        parsed, err = P.parse_time_frame(frame)
        self.assertIsNone(parsed)
        self.assertEqual(err, P.ACK_INVALID)

    def test_weekday_matches_stdlib(self):
        for dt in [datetime.datetime(2000, 1, 1),
                   datetime.datetime(2026, 11, 28),
                   datetime.datetime(2026, 12, 1),
                   datetime.datetime(2024, 2, 29),
                   datetime.datetime(2000, 12, 31),
                   datetime.datetime(2099, 12, 31)]:
            self.assertEqual(P.weekday(dt.year, dt.month, dt.day), dt.isoweekday())


class TestDeviceSim(unittest.TestCase):
    def setUp(self):
        from device_sim import DeviceSim
        self.DeviceSim = DeviceSim

    def test_probe_then_sync(self):
        dev = self.DeviceSim()
        dev.handle_bytes(bytes([P.PROBE]), 0.0)
        ack = P.FrameParser().feed(bytes(dev.tx))
        dev.tx.clear()
        self.assertEqual(ack[0]["result"], P.ACK_INVALID)

        dt = datetime.datetime(2026, 12, 1, 17, 0, 0)
        dev.handle_bytes(P.build_time_frame(dt), 0.1)
        ack = P.FrameParser().feed(bytes(dev.tx))
        dev.tx.clear()
        self.assertEqual(ack[0]["result"], P.ACK_OK)
        self.assertEqual(ack[0]["device_time"], [2026, 12, 1, 17, 0, 0])

    def test_reject_invalid_date(self):
        dev = self.DeviceSim()
        body = bytes([26, 2, 30, 10, 0, 0])
        x = 0
        for b in body:
            x ^= b
        frame = body + bytes([x ^ P.TIME_XOR])
        dev.handle_bytes(bytes([P.PROBE]), 0.0)
        dev.tx.clear()
        dev.handle_bytes(frame, 0.1)
        ack = P.FrameParser().feed(bytes(dev.tx))
        self.assertEqual(ack[0]["result"], P.ACK_INVALID)

    def test_faulty_profile_emits_err(self):
        dev = self.DeviceSim(profile="failing", period=0.1)
        t = 0.0
        kinds = []
        for _ in range(12):
            t += 0.2
            dev.tick(t)
            for f in P.FrameParser().feed(bytes(dev.tx)):
                kinds.append(f["type"])
            dev.tx.clear()
        self.assertIn("ENV", kinds)
        self.assertIn("ERR", kinds)


if __name__ == "__main__":
    unittest.main(verbosity=2)
