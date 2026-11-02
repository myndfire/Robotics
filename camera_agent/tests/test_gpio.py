"""Unit tests for the camera agent GPIO tools."""

from __future__ import annotations

import os
import unittest
from contextlib import asynccontextmanager
from types import SimpleNamespace
from unittest.mock import patch

from embedded_system_services.api_ble import CommandResult

from camera_agent.tools import gpio as gpio_tools


class FakeGpio:
    def __init__(self):
        self.calls: list[tuple] = []
        self.get_result = CommandResult(True, value=1, raw={"value": 1})
        self.set_result = CommandResult(True)
        self.timed_result = CommandResult(True)
        self.mode_result = CommandResult(True)

    async def set(self, pin, value):
        self.calls.append(("set", pin, value))
        return self.set_result

    async def get(self, pin):
        self.calls.append(("get", pin))
        return self.get_result

    async def set_mode(self, pin, mode):
        self.calls.append(("set_mode", pin, mode))
        return self.mode_result

    async def state(self):
        self.calls.append(("state",))
        return CommandResult(True, raw={"pins": []})

    async def set_timed(self, pin, value, duration_sec, final_value):
        self.calls.append(("set_timed", pin, value, duration_sec, final_value))
        return self.timed_result


class FakeClient:
    def __init__(self):
        self.gpio = FakeGpio()


class FakeSession:
    def __init__(self, client: FakeClient):
        self.client = client
        self.entered = 0

    @asynccontextmanager
    async def session(self):
        self.entered += 1
        yield self.client


class FailingSession:
    def __init__(self):
        self.entered = 0

    @asynccontextmanager
    async def session(self):
        self.entered += 1
        raise AssertionError("BLE session should not be opened")
        yield  # pragma: no cover


def make_ctx(client: FakeClient):
    return SimpleNamespace(deps=FakeSession(client))


class GpioToolTests(unittest.IsolatedAsyncioTestCase):
    async def test_set_pin(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        result = await gpio_tools.set_pin(ctx, 14, 1)

        self.assertEqual(result, "GPIO 14 set to 1")
        self.assertEqual(fake.gpio.calls, [("set", 14, 1)])
        self.assertEqual(ctx.deps.entered, 1)

    async def test_configure_pin(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        result = await gpio_tools.configure_pin(ctx, 14, "in")

        self.assertEqual(result, "GPIO 14 configured as in")
        self.assertEqual(fake.gpio.calls, [("set_mode", 14, "in")])

    async def test_read_pin(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        result = await gpio_tools.read_pin(ctx, 14)

        self.assertEqual(result, "GPIO 14 = 1")
        self.assertEqual(fake.gpio.calls, [("get", 14)])

    async def test_read_pin_not_configured(self):
        fake = FakeClient()
        fake.gpio.get_result = CommandResult(False, "not_configured")
        ctx = make_ctx(fake)
        result = await gpio_tools.read_pin(ctx, 14)

        self.assertIn("not configured", result)

    async def test_set_pin_timed(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        result = await gpio_tools.set_pin_timed(ctx, 14, 0, 5, 1)

        self.assertIn("the device will set it to 1 afterward", result)
        self.assertEqual(fake.gpio.calls, [("set_timed", 14, 0, 5, 1)])

    async def test_set_pin_timed_rejects_invalid_final(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        result = await gpio_tools.set_pin_timed(ctx, 14, 0, 5, 2)

        self.assertIn("final_value must be 0 or 1", result)
        self.assertEqual(fake.gpio.calls, [])
        self.assertEqual(ctx.deps.entered, 0)

    async def test_set_pin_timed_rejects_invalid_duration(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        result = await gpio_tools.set_pin_timed(ctx, 14, 0, 0, 1)

        self.assertIn("duration_sec must be", result)
        self.assertEqual(fake.gpio.calls, [])
        self.assertEqual(ctx.deps.entered, 0)

    async def test_set_device_active_high(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        env = {"CAMERA_AGENT_GPIO_DEVICES": '{"motor":{"pin":14}}'}
        with patch.dict(os.environ, env, clear=False):
            result = await gpio_tools.set_device(ctx, "motor", True)

        self.assertEqual(result, "motor turned on (GPIO 14 = 1)")
        self.assertEqual(fake.gpio.calls, [("set", 14, 1)])

    async def test_set_device_active_low(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        env = {
            "CAMERA_AGENT_GPIO_DEVICES": (
                '{"pump":{"pin":1,"active_high":false}}'
            )
        }
        with patch.dict(os.environ, env, clear=False):
            result = await gpio_tools.set_device(ctx, "pump", True)

        self.assertEqual(result, "pump turned on (GPIO 1 = 0)")
        self.assertEqual(fake.gpio.calls, [("set", 1, 0)])

    async def test_set_device_timed_maps_final(self):
        fake = FakeClient()
        ctx = make_ctx(fake)
        env = {
            "CAMERA_AGENT_GPIO_DEVICES": (
                '{"pump":{"pin":1,"active_high":false}}'
            )
        }
        with patch.dict(os.environ, env, clear=False):
            result = await gpio_tools.set_device_timed(ctx, "pump", True, 2, False)

        self.assertIn("the device will turn it off afterward", result)
        self.assertEqual(fake.gpio.calls, [("set_timed", 1, 0, 2, 1)])

    async def test_unknown_device_does_not_use_ble(self):
        ctx = SimpleNamespace(deps=FailingSession())
        env = {"CAMERA_AGENT_GPIO_DEVICES": '{"motor":{"pin":14}}'}
        with patch.dict(os.environ, env, clear=False):
            result = await gpio_tools.set_device(ctx, "pump", True)

        self.assertIn("Unknown device 'pump'", result)
        self.assertEqual(ctx.deps.entered, 0)


class DeviceMapTests(unittest.TestCase):
    def test_reserved_pin_rejected(self):
        env = {"CAMERA_AGENT_GPIO_DEVICES": '{"bad":{"pin":0}}'}
        with patch.dict(os.environ, env, clear=False):
            with self.assertRaises(ValueError) as ctx:
                gpio_tools.load_device_map()
        self.assertIn("reserved pin", str(ctx.exception))

    def test_invalid_json_rejected(self):
        env = {"CAMERA_AGENT_GPIO_DEVICES": "not-json"}
        with patch.dict(os.environ, env, clear=False):
            with self.assertRaises(ValueError) as ctx:
                gpio_tools.load_device_map()
        self.assertIn("not valid JSON", str(ctx.exception))

    def test_valid_device(self):
        env = {
            "CAMERA_AGENT_GPIO_DEVICES": (
                '{"motor":{"pin":14,"active_high":true,"description":"M"}}'
            )
        }
        with patch.dict(os.environ, env, clear=False):
            devices = gpio_tools.load_device_map()
        self.assertEqual(devices["motor"]["pin"], 14)
        self.assertTrue(devices["motor"]["active_high"])


if __name__ == "__main__":
    unittest.main()
