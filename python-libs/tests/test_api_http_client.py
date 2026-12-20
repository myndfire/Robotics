"""Tests for the ApiHTTP host client, against a stdlib fake camera server.

No hardware is needed: a threaded ``http.server`` speaks the same JSON wire
format as the firmware. Run from ``python-libs``:

    uv run python -m unittest discover -s tests -v
"""

from __future__ import annotations

import json
import threading
import unittest
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlsplit

from embedded_system_services.api_http import (
    ApiHttpClient,
    ApiHttpError,
    CameraSettings,
    CommandResult,
)

CAMERA_ID = "CAM-A1B2C3"
JPEG = b"\xff\xd8" + b"fake-jpeg-body" + b"\xff\xd9"

INFO = {
    "id": CAMERA_ID,
    "ip": "192.168.1.42",
    "mac": "AA:BB:CC:DD:EE:FF",
    "rssi": -54,
    "channel": 6,
    "ap_clients": 0,
    "uptime_ms": 123456,
    "free_heap": 180000,
    "psram_free": 7000000,
    "frame_size": "qvga",
    "quality": 12,
    "ap_ip": "192.168.4.1",
    "firmware": "ApiHTTP 1.1.0",
}

SETTINGS = CameraSettings().to_dict()

PARAMS = {
    "quality": {"min": 0, "max": 63, "def": 20},
    "size": {"type": "enum", "values": ["qvga", "vga"], "def": "qvga"},
}


class FakeCameraHandler(BaseHTTPRequestHandler):
    """Minimal ApiHTTP stand-in. Class attributes hold per-test configuration."""

    camera_id = CAMERA_ID
    capture_payload = JPEG
    settings: dict = dict(SETTINGS)
    requests: list[tuple[str, str, str]] = []

    def log_message(self, *args):  # keep test output clean
        return

    def _send(self, status: int, payload, content_type: str = "application/json") -> None:
        body = payload if isinstance(payload, bytes) else json.dumps(payload).encode()
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Camera-Id", self.camera_id)
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):  # noqa: N802 - http.server API
        path = urlsplit(self.path).path
        type(self).requests.append(("GET", path, ""))
        if path == "/info":
            self._send(200, INFO)
        elif path == "/camera/capture":
            self._send(200, self.capture_payload, "image/jpeg")
        elif path == "/camera/settings":
            self._send(200, {"settings": self.settings})
        elif path == "/camera/params":
            self._send(200, {"params": PARAMS})
        elif path == "/gpio/state":
            self._send(200, {"id": 1, "ok": True, "pins": [{"pin": 40, "value": 0, "mode": "out"}]})
        elif path == "/gpio/capabilities":
            self._send(200, {"protocol": 1, "firmware": "1.0.0", "ops": ["gpio.set"]})
        else:
            self._send(404, {"error": "not_found"})

    def do_POST(self):  # noqa: N802 - http.server API
        path = urlsplit(self.path).path
        length = int(self.headers.get("Content-Length", "0"))
        body = self.rfile.read(length).decode()
        type(self).requests.append(("POST", path, body))
        payload = json.loads(body) if body else {}

        if path == "/camera/settings":
            # Merge the sent keys the way the firmware does, then echo the
            # whole settings envelope.
            merged = dict(type(self).settings)
            merged.update(payload)
            type(self).settings = merged
            self._send(200, {"settings": merged})
        elif path == "/camera/command":
            if payload.get("cmd") == "flash_on":
                self._send(200, {"ok": True, "flash": True})
            elif payload.get("cmd") in ("snapshot", "flash_snapshot"):
                self._send(200, {"ok": True, "frame": {"width": 320, "height": 240, "bytes": len(JPEG)}})
            else:
                self._send(400, {"error": "unknown_cmd"})
        elif path == "/config":
            new_id = f"{str(payload.get('prefix', '')).upper()}-A1B2C3"
            self._send(200, {"id": new_id, "prefix": new_id.split("-")[0], "reboot_required": True})
        elif path == "/camera/factory_settings":
            self._send(200, {
                "factory_settings": CameraSettings().to_dict(),
                "applied": False,
                "reboot_required": True,
            })
        elif path == "/gpio/command":
            op = payload.get("op")
            if payload.get("pin") == 3:
                self._send(200, {"id": payload.get("id"), "ok": False, "error": "pin_reserved"})
            elif op == "gpio.get":
                self._send(200, {"id": payload.get("id"), "ok": True, "value": 1})
            elif op == "gpio.state":
                self._send(200, {"id": payload.get("id"), "ok": True,
                                 "pins": [{"pin": 40, "value": 0, "mode": "out"}]})
            else:
                self._send(200, {"id": payload.get("id"), "ok": True})
        elif path == "/reboot":
            self._send(200, {"status": "rebooting"})
        elif path == "/wifi/reset":
            self._send(200, {"status": "resetting"})
        else:
            self._send(404, {"error": "not_found"})


class FakeCamera:
    """Runs FakeCameraHandler on an ephemeral port for one test."""

    def __init__(self):
        self.server = ThreadingHTTPServer(("127.0.0.1", 0), FakeCameraHandler)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)

    @property
    def port(self) -> int:
        return self.server.server_address[1]

    def __enter__(self) -> "FakeCamera":
        FakeCameraHandler.requests = []
        FakeCameraHandler.camera_id = CAMERA_ID
        FakeCameraHandler.capture_payload = JPEG
        FakeCameraHandler.settings = dict(SETTINGS)
        self.thread.start()
        return self

    def __exit__(self, *exc_info: object) -> None:
        self.server.shutdown()
        self.server.server_close()


class ApiHttpClientTest(unittest.IsolatedAsyncioTestCase):
    def client(self, camera: FakeCamera, **kwargs) -> ApiHttpClient:
        return ApiHttpClient("127.0.0.1", port=camera.port, **kwargs)

    async def test_info(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                info = await client.info()
        self.assertEqual(info.id, CAMERA_ID)
        self.assertEqual(info.ip, "192.168.1.42")
        self.assertEqual(info.rssi, -54)
        self.assertEqual(info.frame_size, "qvga")
        self.assertEqual(info.channel, 6)
        self.assertEqual(info.ap_clients, 0)
        self.assertEqual(info.firmware, "ApiHTTP 1.1.0")

    async def test_capture_returns_bytes(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                data = await client.capture()
        self.assertTrue(data.startswith(b"\xff\xd8"))
        self.assertTrue(data.endswith(b"\xff\xd9"))
        self.assertEqual(data, JPEG)

    async def test_capture_requests_flash(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                await client.capture(flash=True)
        self.assertIn(("GET", "/camera/capture", ""), FakeCameraHandler.requests)

    async def test_capture_rejects_non_jpeg(self):
        with FakeCamera() as camera:
            FakeCameraHandler.capture_payload = b"<html>not a photo</html>"
            async with self.client(camera) as client:
                with self.assertRaises(ApiHttpError) as raised:
                    await client.capture()
        self.assertEqual(raised.exception.status, 502)
        self.assertIn("JPEG", raised.exception.body)

    async def test_settings_round_trip(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                settings = await client.settings()
                self.assertEqual(settings.size, "qvga")
                self.assertEqual(settings.quality, 20)
                self.assertFalse(settings.vflip)
                self.assertTrue(settings.aec)

                updated = await client.update_settings(quality=10, size="vga")
        self.assertEqual(updated.quality, 10)
        self.assertEqual(updated.size, "vga")
        # Keys that were not sent keep their previous value.
        self.assertFalse(updated.vflip)

    async def test_update_settings_sends_only_given_keys(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                await client.update_settings(quality=10)
        posts = [r for r in FakeCameraHandler.requests if r[0] == "POST"]
        self.assertEqual(posts, [("POST", "/camera/settings", '{"quality":10}')])

    async def test_update_settings_rejects_unknown_key(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                with self.assertRaises(ValueError):
                    await client.update_settings(exposure=3)

    async def test_params_returns_schema(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                schema = await client.params()
        self.assertEqual(schema["quality"]["max"], 63)

    async def test_command_snapshot_returns_frame_info(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                reply = await client.command("snapshot")
        self.assertTrue(reply["ok"])
        self.assertEqual(reply["frame"]["width"], 320)

    async def test_command_flash_on(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                reply = await client.command("flash_on")
        self.assertTrue(reply["flash"])

    async def test_error_maps_to_exception(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                with self.assertRaises(ApiHttpError) as raised:
                    await client._request("GET", "/missing")
        self.assertEqual(raised.exception.status, 404)
        self.assertEqual(raised.exception.body, "not_found")

    async def test_rename_returns_new_id(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                new_id = await client.rename("GARAGE")
        self.assertEqual(new_id, "GARAGE-A1B2C3")
        posts = [r for r in FakeCameraHandler.requests if r[0] == "POST"]
        self.assertEqual(posts[0][2], '{"prefix":"GARAGE"}')

    async def test_store_factory_settings_does_not_apply(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                reply = await client.store_factory_settings()
        self.assertFalse(reply["applied"])
        self.assertTrue(reply["reboot_required"])
        self.assertEqual(reply["factory_settings"]["quality"], 20)

    async def test_gpio_set_and_get(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                set_result = await client.gpio.set(40, 1)
                get_result = await client.gpio.get(40)
        self.assertTrue(set_result.ok)
        self.assertEqual(get_result.value, 1)
        posts = [r for r in FakeCameraHandler.requests if r[0] == "POST"]
        self.assertEqual(posts[0][1], "/gpio/command")
        self.assertIn('"op":"gpio.set"', posts[0][2])

    async def test_gpio_reserved_pin_is_reported(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                result = await client.gpio.set(3, 1)
        self.assertFalse(result.ok)
        self.assertEqual(result.error, "pin_reserved")

    async def test_gpio_set_timed_uses_milliseconds(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                await client.gpio.set_timed(40, 1, 1.5, 0)
        body = [r for r in FakeCameraHandler.requests if r[0] == "POST"][0][2]
        self.assertIn('"duration_ms":1500', body)

    async def test_gpio_set_timed_rejects_bad_duration(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                result = await client.gpio.set_timed(40, 1, 0, 0)
        self.assertFalse(result.ok)

    async def test_gpio_state_returns_pins(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                result = await client.gpio.state()
        self.assertTrue(result.ok)
        self.assertEqual(result.raw["pins"][0]["pin"], 40)

    async def test_gpio_capabilities(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                caps = await client.gpio.capabilities()
        self.assertEqual(caps["protocol"], 1)

    async def test_reboot_and_reset_return_status(self):
        with FakeCamera() as camera:
            async with self.client(camera) as client:
                self.assertEqual(await client.reboot(), "rebooting")
                self.assertEqual(await client.reset_wifi(), "resetting")

    async def test_id_mismatch_is_reported(self):
        with FakeCamera() as camera:
            async with self.client(camera, expected_id="OTHER-000000") as client:
                with self.assertRaises(ApiHttpError) as raised:
                    await client.info()
        self.assertEqual(raised.exception.status, 409)
        self.assertIn("id mismatch", raised.exception.body)

    async def test_matching_id_is_accepted(self):
        with FakeCamera() as camera:
            async with self.client(camera, expected_id=CAMERA_ID) as client:
                info = await client.info()
        self.assertEqual(info.id, CAMERA_ID)


class CameraSettingsTest(unittest.TestCase):
    def test_defaults_match_the_firmware_schema(self):
        settings = CameraSettings()
        self.assertEqual(settings.quality, 20)
        self.assertTrue(settings.aec)
        self.assertEqual(settings.flash_gain, 20)
        self.assertEqual(settings.flash_shutter, 800)

    def test_from_json_ignores_unknown_keys(self):
        settings = CameraSettings.from_json(
            {"quality": 9, "future_key": 1, "size": "vga"}
        )
        self.assertEqual(settings.quality, 9)
        self.assertEqual(settings.size, "vga")

    def test_to_dict_lists_every_key_in_order(self):
        self.assertEqual(
            list(CameraSettings().to_dict()),
            list(
                (
                    "size", "quality", "brightness", "contrast", "saturation",
                    "effect", "vflip", "hflip", "wb", "aec", "shutter", "gain",
                    "flash_gain", "flash_shutter",
                )
            ),
        )

    def test_bool_round_trip(self):
        settings = CameraSettings(vflip=False, hflip=True, aec=False)
        reparsed = CameraSettings.from_json(settings.to_dict())
        self.assertFalse(reparsed.vflip)
        self.assertTrue(reparsed.hflip)
        self.assertFalse(reparsed.aec)


if __name__ == "__main__":
    unittest.main()
