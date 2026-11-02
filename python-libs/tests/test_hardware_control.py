"""Tests for the HC00 HardwareControl client."""

from __future__ import annotations

import asyncio
import json
import unittest

from embedded_system_services.api_ble.client import (
    ApiBleClient,
    Capabilities,
    CommandResult,
)


class FakeBle:
    def __init__(self, client: ApiBleClient, respond: bool = True):
        self.client = client
        self.respond = respond
        self.is_connected = True
        self.writes: list[dict] = []

    async def write_gatt_char(self, char, data, response=True):
        payload = json.loads(data.decode())
        self.writes.append(payload)
        if self.respond:
            reply = {"id": payload["id"], "ok": True}
            if payload["op"] == "gpio.get":
                reply["value"] = 1
            self.client._on_hc_notify(None, json.dumps(reply).encode())


def make_client(mtu=185, ops=None, respond=True):
    client = ApiBleClient()
    client._hc_available = True
    client._hc_mtu = mtu
    client._chunk_timeout = 0.05
    client.capabilities = Capabilities(
        protocol=1,
        firmware="1.0.0",
        ops=set(
            ops
            if ops is not None
            else [
                "gpio.set",
                "gpio.get",
                "gpio.set_mode",
                "gpio.set_timed",
                "gpio.state",
            ]
        ),
    )
    fake = FakeBle(client, respond=respond)
    client._client = fake
    return client, fake


class HardwareControlTests(unittest.IsolatedAsyncioTestCase):
    async def test_execute_correlates_id(self):
        client, fake = make_client()
        result = await client.execute("gpio.set", pin=14, value=1)

        self.assertTrue(result.ok)
        self.assertEqual(result.raw["id"], 1)
        self.assertEqual(fake.writes[0]["op"], "gpio.set")

    async def test_set_timed_payload(self):
        client, fake = make_client()
        result = await client.gpio.set_timed(14, 0, 5, 1)

        self.assertTrue(result.ok)
        self.assertEqual(
            fake.writes[0],
            {
                "id": 1,
                "op": "gpio.set_timed",
                "pin": 14,
                "value": 0,
                "duration_ms": 5000,
                "final_value": 1,
            },
        )

    async def test_timeout(self):
        client, _ = make_client(respond=False)
        result = await client.gpio.set(14, 1)

        self.assertFalse(result.ok)
        self.assertIn("Timed out", result.error)

    async def test_capability_rejection(self):
        client, fake = make_client(ops=["gpio.get"])
        result = await client.gpio.set(14, 1)

        self.assertFalse(result.ok)
        self.assertIn("does not support", result.error)
        self.assertEqual(fake.writes, [])

    async def test_mtu_rejection(self):
        client, fake = make_client(mtu=20)
        result = await client.gpio.set_timed(14, 0, 5, 1)

        self.assertFalse(result.ok)
        self.assertIn("MTU too small", result.error)
        self.assertEqual(fake.writes, [])

    async def test_event_collection(self):
        client, _ = make_client()
        client._on_hc_notify(
            None,
            json.dumps(
                {"event": "gpio.final", "id": 7, "pin": 14, "value": 1}
            ).encode(),
        )

        events = client.drain_events()
        self.assertEqual(len(events), 1)
        self.assertEqual(events[0]["event"], "gpio.final")
        self.assertEqual(client.drain_events(), [])


if __name__ == "__main__":
    unittest.main()
