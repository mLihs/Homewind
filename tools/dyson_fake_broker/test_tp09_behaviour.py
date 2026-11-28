#!/usr/bin/env python3
"""Host check: fake broker mirrors real TP09 findings from P0 (2026-11-28)."""

from __future__ import annotations

import socket
import struct
import threading
import time
import unittest

from fake_dyson_broker import BrokerConfig, FakeDysonBroker, encode_remaining_length, mqtt_str

SERIAL = "K3G-EU-TEST0001"
PASSWORD = "x" * 88


def free_port() -> int:
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def connect_packet(flags: int) -> bytes:
    body = mqtt_str("MQTT") + bytes([4, flags]) + struct.pack("!H", 30)
    body += mqtt_str("hw-test-0") + mqtt_str(SERIAL) + mqtt_str(PASSWORD)
    return bytes([0x10]) + encode_remaining_length(len(body)) + body


def publish_packet(topic: str, pkt_id: int) -> bytes:
    payload = b'{"msg":"STATE-SET","data":{"fpwr":"ON","auto":"OFF","fnsp":"0003"}}'
    body = mqtt_str(topic) + struct.pack("!H", pkt_id) + payload
    return bytes([0x32]) + encode_remaining_length(len(body)) + body


class Tp09BehaviourTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.port = free_port()
        cls.broker = FakeDysonBroker(
            BrokerConfig(
                host="127.0.0.1",
                port=cls.port,
                serial=SERIAL,
                product="438E",
                mdns_product="438",
                password=PASSWORD,
                password_is_sticker=False,
            )
        )
        threading.Thread(target=cls.broker.serve_forever, daemon=True).start()
        time.sleep(0.2)

    def open(self) -> socket.socket:
        c = socket.create_connection(("127.0.0.1", self.port), 2)
        c.settimeout(2)
        return c

    def test_connect_without_clean_session_refused(self):
        with self.open() as c:
            c.sendall(connect_packet(0xC0))
            self.assertEqual(c.recv(4), bytes([0x20, 0x02, 0x00, 0x03]))

    def test_connect_with_clean_session_ok(self):
        with self.open() as c:
            c.sendall(connect_packet(0xC2))
            self.assertEqual(c.recv(4), bytes([0x20, 0x02, 0x00, 0x00]))

    def test_wrong_product_acked_but_ignored(self):
        with self.open() as c:
            c.sendall(connect_packet(0xC2))
            c.recv(4)
            c.sendall(publish_packet(f"438/{SERIAL}/command", 1))
            self.assertEqual(c.recv(4), struct.pack("!BBH", 0x40, 0x02, 1))
            c.sendall(publish_packet(f"438E/{SERIAL}/command", 2))
            self.assertEqual(c.recv(4), struct.pack("!BBH", 0x40, 0x02, 2))
        applied = {e["topic"]: e["applied"] for e in self.broker.commands}
        self.assertFalse(applied[f"438/{SERIAL}/command"])
        self.assertTrue(applied[f"438E/{SERIAL}/command"])


if __name__ == "__main__":
    unittest.main()
