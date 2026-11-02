"""Tests for the persistent BLE session wrapper."""

from __future__ import annotations

import asyncio
import unittest

from camera_agent.ble import BleSession


class FakeClient:
    def __init__(self):
        self.connected = False
        self.connect_count = 0
        self.disconnect_count = 0

    @property
    def is_connected(self) -> bool:
        return self.connected

    async def connect(self):
        self.connect_count += 1
        self.connected = True
        return True

    async def disconnect(self):
        self.disconnect_count += 1
        self.connected = False


class BleSessionTests(unittest.IsolatedAsyncioTestCase):
    async def test_reuses_connection(self):
        client = FakeClient()
        session = BleSession(client=client)
        self.assertEqual(client.connect_count, 0)

        async with session.session() as first:
            self.assertIs(first, client)
        async with session.session() as second:
            self.assertIs(second, client)

        self.assertEqual(client.connect_count, 1)
        self.assertEqual(client.disconnect_count, 0)
        self.assertTrue(session.is_connected)

    async def test_reconnects_after_disconnect(self):
        client = FakeClient()
        session = BleSession(client=client)

        async with session.session():
            pass
        client.connected = False

        async with session.session():
            pass

        self.assertEqual(client.connect_count, 2)
        self.assertTrue(session.is_connected)

    async def test_exception_drops_connection(self):
        client = FakeClient()
        session = BleSession(client=client)

        with self.assertRaises(RuntimeError):
            async with session.session():
                raise RuntimeError("BLE failed")

        self.assertFalse(session.is_connected)
        self.assertEqual(client.disconnect_count, 1)

    async def test_serializes_sessions(self):
        client = FakeClient()
        session = BleSession(client=client)
        active = 0
        max_active = 0

        async def worker():
            nonlocal active, max_active
            async with session.session():
                active += 1
                max_active = max(max_active, active)
                await asyncio.sleep(0.02)
                active -= 1

        await asyncio.gather(worker(), worker())
        self.assertEqual(max_active, 1)

    async def test_close(self):
        client = FakeClient()
        session = BleSession(client=client)

        async with session.session():
            pass
        await session.close()

        self.assertFalse(session.is_connected)
        self.assertEqual(client.disconnect_count, 1)


if __name__ == "__main__":
    unittest.main()
