import unittest

from server import Bridge, parse_board_line


class ProtocolTests(unittest.TestCase):
    def test_accepts_complete_env_only(self):
        self.assertEqual(
            parse_board_line("ENV,12,24.5,61.0,OK\r\n"),
            {"type": "ENV", "seq": 12, "temperature": 24.5, "humidity": 61.0},
        )
        self.assertIsNone(parse_board_line("ENV,12,24.5,61.0,ERR"))
        self.assertIsNone(parse_board_line("ENV,12,250,61.0,OK"))

    def test_error_does_not_replace_last_valid_sample(self):
        bridge = Bridge("COM-test")
        bridge._accept_line(b"ENV,1,23.0,58.0,OK")
        bridge._accept_line(b"ERR,DHT11,3")
        state = bridge.status()
        self.assertEqual(state["temperature"], 23.0)
        self.assertEqual(state["humidity"], 58.0)
        self.assertEqual(state["sensor_status"], "error")
        self.assertEqual(state["sensor_error"], "DHT11 错误码 3")

    def test_sequence_wrap_keeps_history_but_restart_clears_it(self):
        bridge = Bridge("COM-test")
        bridge._accept_line(b"ENV,255,23.0,58.0,OK")
        bridge._accept_line(b"ENV,0,23.1,58.1,OK")
        self.assertEqual(len(bridge.status()["history"]), 2)
        bridge._accept_line(b"ENV,50,23.2,58.2,OK")
        bridge._accept_line(b"ENV,0,23.3,58.3,OK")
        self.assertEqual(len(bridge.status()["history"]), 1)

    def test_ack_and_time_are_separate_messages(self):
        self.assertEqual(parse_board_line("ACK,27"), {"type": "ACK", "value": "27"})
        self.assertEqual(parse_board_line("TIME,OK"), {"type": "TIME", "value": "OK"})
        self.assertEqual(parse_board_line("TIME,INVALID"), {"type": "TIME", "value": "INVALID"})

    def test_connecting_serial_requests_pc_clock_sync(self):
        bridge = Bridge("COM-test")
        bridge._set_connected(True)
        self.assertEqual(bridge.status()["sync_status"], "pending")
        self.assertIn("电脑本地时间", bridge.status()["sync_message"])


if __name__ == "__main__":
    unittest.main()
