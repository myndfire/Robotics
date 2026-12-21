"""HTTP client for ApiHTTP camera firmware.

Usage:
    from embedded_system_services.api_http import ApiHttpClient

    async with ApiHttpClient("192.168.1.42") as cam:
        info = await cam.info()
        jpeg = await cam.capture(flash=True)
        settings = await cam.settings()
        await cam.update_settings(quality=10, size="vga")
        schema = await cam.params()
        frame = await cam.command("flash_snapshot")
        new_id = await cam.rename("GARAGE")
        await cam.reboot()
        await cam.reset_wifi()

Every request carries the camera ID in the X-Camera-Id header. Pass
expected_id when a host keeps a roster, so an address that now belongs to a
different camera is reported instead of silently monitored.
"""

from __future__ import annotations

import json
import math
from dataclasses import dataclass
from typing import Any, Mapping

import httpx

from embedded_system_services.command_result import CommandResult

__all__ = ["ApiHttpClient", "ApiHttpError", "CameraInfo", "CameraSettings", "DisplayController", "GpioController"]

JPEG_SOI = b"\xff\xd8"
JPEG_EOI = b"\xff\xd9"

#: Keys accepted by CameraSettings, in firmware order. Mirrors the shared
#: schema in firmware/services/CameraSettings.
SETTINGS_KEYS = (
    "size",
    "quality",
    "brightness",
    "contrast",
    "saturation",
    "effect",
    "vflip",
    "hflip",
    "wb",
    "aec",
    "shutter",
    "gain",
    "flash_gain",
    "flash_shutter",
)


class ApiHttpError(Exception):
    """Raised when the camera answers with an error or an invalid payload.

    Attributes:
        status: HTTP status code, or 502 for a malformed success response.
        body: response body text, or a description for client-side checks.
    """

    def __init__(self, status: int, body: str):
        self.status = status
        self.body = body
        super().__init__(f"HTTP {status}: {body}")


@dataclass
class CameraInfo:
    """Parsed GET /info payload."""

    id: str
    ip: str
    mac: str
    rssi: int
    uptime_ms: int
    free_heap: int
    psram_free: int
    frame_size: str
    quality: int
    firmware: str
    #: Setup access point address ("0.0.0.0" when it did not start). The
    #: default keeps an older firmware payload parseable.
    ap_ip: str = ""
    #: Wi-Fi channel in use; the access point follows the station channel.
    channel: int = 0
    #: Clients joined to the setup access point right now.
    ap_clients: int = 0

    @classmethod
    def from_json(cls, data: Mapping[str, Any]) -> "CameraInfo":
        return cls(
            id=str(data.get("id", "")),
            ip=str(data.get("ip", "")),
            mac=str(data.get("mac", "")),
            rssi=int(data.get("rssi", 0)),
            uptime_ms=int(data.get("uptime_ms", 0)),
            free_heap=int(data.get("free_heap", 0)),
            psram_free=int(data.get("psram_free", 0)),
            frame_size=str(data.get("frame_size", "")),
            quality=int(data.get("quality", 0)),
            firmware=str(data.get("firmware", "")),
            ap_ip=str(data.get("ap_ip", "")),
            channel=int(data.get("channel", 0)),
            ap_clients=int(data.get("ap_clients", 0)),
        )


@dataclass
class CameraSettings:
    """Camera settings as carried by GET/POST /camera/settings.

    Defaults mirror the shared firmware schema, so a client that changes one
    key still sends a complete, valid value set.
    """

    size: str = "qvga"
    quality: int = 20
    brightness: int = 0
    contrast: int = 0
    saturation: int = 0
    effect: int = 0
    vflip: bool = False
    hflip: bool = False
    wb: str = "auto"
    aec: bool = True
    shutter: int = 0
    gain: int = 0
    flash_gain: int = 20
    flash_shutter: int = 800

    @classmethod
    def from_json(cls, data: Mapping[str, Any]) -> "CameraSettings":
        """Build from the ``{"settings":{...}}`` payload the firmware sends.

        Unknown keys are ignored and missing keys keep their default, so a
        newer firmware can add settings without breaking an older client.
        """
        settings = cls()
        for key, value in data.items():
            if key in SETTINGS_KEYS:
                setattr(settings, key, value)
        return settings

    def to_dict(self) -> dict[str, Any]:
        """Every key in firmware order, ready to send back as JSON."""
        return {key: getattr(self, key) for key in SETTINGS_KEYS}


class GpioController:
    """Typed GPIO facade over ``POST /gpio/command``.

    The method names and return type match the BLE client's GPIO facade, so
    agent tools can move between transports without changing a line.
    """

    def __init__(self, client: "ApiHttpClient"):
        self._client = client
        self._next_id = 1

    async def execute(self, op: str, **arguments: Any) -> CommandResult:
        """Send one HC00 command and parse the reply."""
        payload: dict[str, Any] = {"id": self._next_id, "op": op, **arguments}
        self._next_id += 1
        response = await self._client._request(
            "POST", "/gpio/command", json_body=payload
        )
        data = response.json()
        return CommandResult(
            ok=bool(data.get("ok", False)),
            error=str(data.get("error", "")),
            value=data.get("value"),
            raw=data,
        )

    async def set(self, pin: int, value: int) -> CommandResult:
        return await self.execute("gpio.set", pin=pin, value=value)

    async def get(self, pin: int) -> CommandResult:
        return await self.execute("gpio.get", pin=pin)

    async def set_mode(self, pin: int, mode: str) -> CommandResult:
        return await self.execute("gpio.set_mode", pin=pin, mode=mode)

    async def state(self) -> CommandResult:
        return await self.execute("gpio.state")

    async def set_timed(
        self,
        pin: int,
        value: int,
        duration_sec: float,
        final_value: int,
    ) -> CommandResult:
        if not math.isfinite(duration_sec) or duration_sec <= 0:
            return CommandResult(False, "duration_sec must be positive")
        duration_ms = max(1, round(duration_sec * 1000))
        if duration_ms > 0xFFFFFFFF:
            return CommandResult(False, "duration_sec is too large")
        return await self.execute(
            "gpio.set_timed",
            pin=pin,
            value=value,
            duration_ms=duration_ms,
            final_value=final_value,
        )

    async def capabilities(self) -> dict[str, Any]:
        """GET /gpio/capabilities."""
        response = await self._client._request("GET", "/gpio/capabilities")
        return response.json()


class DisplayController:
    """Typed display facade over ``POST /display/command``.

    The OLED has four lines numbered 0-3. Any line can be written; there is no
    line ownership. ``font`` is optional and one of ``small``, ``medium``,
    ``large``.
    """

    def __init__(self, client: "ApiHttpClient"):
        self._client = client
        self._next_id = 1

    async def execute(self, op: str, **arguments: Any) -> CommandResult:
        """Send one display command and parse the reply."""
        payload: dict[str, Any] = {"id": self._next_id, "op": op, **arguments}
        self._next_id += 1
        response = await self._client._request(
            "POST", "/display/command", json_body=payload
        )
        data = response.json()
        return CommandResult(
            ok=bool(data.get("ok", False)),
            error=str(data.get("error", "")),
            value=data.get("value"),
            raw=data,
        )

    async def set(
        self,
        line: int,
        text: str,
        font: str | None = None,
    ) -> CommandResult:
        """Write ``text`` to one display line; optionally change its font."""
        arguments: dict[str, Any] = {"line": line, "text": text}
        if font is not None:
            arguments["font"] = font
        return await self.execute("display.set", **arguments)

    async def clear(self, line: int) -> CommandResult:
        """Blank one display line and forget its text."""
        return await self.execute("display.clear", line=line)

    async def capabilities(self) -> dict[str, Any]:
        """GET /display/capabilities."""
        response = await self._client._request("GET", "/display/capabilities")
        return response.json()


class ApiHttpClient:
    """Async client for one ApiHTTP camera.

    Args:
        host: IP address, e.g. ``192.168.1.42``.
        port: HTTP port, default 80.
        expected_id: camera ID this host expects, e.g. ``GARAGE-A1B2C3``.
        timeout: per-request timeout in seconds.
        transport: an existing ``httpx.AsyncClient`` to reuse. Useful when one
            host polls several cameras and wants one connection pool.

    The client is safe to use as an async context manager; ``aclose()`` closes
    the underlying connections.
    """

    def __init__(
        self,
        host: str,
        *,
        port: int = 80,
        expected_id: str | None = None,
        timeout: float = 5.0,
        transport: httpx.AsyncClient | None = None,
    ):
        if not host:
            raise ValueError("host must not be empty")
        self.host = host
        self.port = port
        self.expected_id = expected_id
        self.timeout = timeout
        self._owns_transport = transport is None
        self.gpio = GpioController(self)
        self.display = DisplayController(self)
        self._client = transport or httpx.AsyncClient(
            base_url=self._base_url(), timeout=timeout
        )

    # ── lifecycle ────────────────────────────────────────────────────────

    async def __aenter__(self) -> "ApiHttpClient":
        return self

    async def __aexit__(self, *exc_info: object) -> None:
        await self.aclose()

    async def aclose(self) -> None:
        if self._owns_transport:
            await self._client.aclose()

    # ── endpoints ────────────────────────────────────────────────────────

    async def info(self) -> CameraInfo:
        """GET /info."""
        response = await self._request("GET", "/info")
        return CameraInfo.from_json(json.loads(response.text))

    async def capture(self, *, flash: bool = False) -> bytes:
        """GET /camera/capture and return the JPEG bytes.

        Raises ApiHttpError(502, ...) when the payload is not a JPEG.
        """
        path = "/camera/capture"
        if flash:
            path += "?flash=1"
        response = await self._request("GET", path)
        data = response.content
        if not data.startswith(JPEG_SOI) or not data.endswith(JPEG_EOI):
            raise ApiHttpError(502, "capture: payload is not a JPEG")
        return data

    async def settings(self) -> CameraSettings:
        """GET /camera/settings."""
        response = await self._request("GET", "/camera/settings")
        return CameraSettings.from_json(response.json()["settings"])

    async def update_settings(self, **changes: Any) -> CameraSettings:
        """POST /camera/settings with only the supplied keys.

        The firmware merges the keys into its current settings, applies them
        and writes the result to NVS, so the change survives a reboot. Returns
        the complete settings the camera reports afterwards.
        """
        unknown = sorted(set(changes) - set(SETTINGS_KEYS))
        if unknown:
            raise ValueError(f"unknown setting(s): {', '.join(unknown)}")

        response = await self._request(
            "POST", "/camera/settings", json_body=changes
        )
        return CameraSettings.from_json(response.json()["settings"])

    async def params(self) -> dict[str, Any]:
        """GET /camera/params: the schema of every setting.

        Shape: ``{"quality":{"min":0,"max":63,"def":20}, ...}``.
        """
        response = await self._request("GET", "/camera/params")
        return response.json()["params"]

    async def command(self, cmd: str) -> dict[str, Any]:
        """POST /camera/command, the BLE CA01 commands over HTTP.

        ``cmd`` is "snapshot", "flash_snapshot", "flash_on" or "flash_off".
        A still command replies with the frame size, not the image; fetch the
        bytes with :meth:`capture`.
        """
        response = await self._request(
            "POST", "/camera/command", json_body={"cmd": cmd}
        )
        return response.json()

    async def store_factory_settings(self) -> dict[str, Any]:
        """POST /camera/factory_settings: save factory values, apply nothing.

        The running camera keeps its settings; the next boot starts on the
        factory values. Returns the whole reply, including
        ``factory_settings``, ``applied`` and ``reboot_required``.
        """
        response = await self._request("POST", "/camera/factory_settings")
        return response.json()

    async def rename(self, prefix: str) -> str:
        """POST /config and return the new camera ID.

        The new name takes effect after the next reboot.
        """
        response = await self._request(
            "POST", "/config", json_body={"prefix": prefix}
        )
        return str(response.json().get("id", ""))

    async def reboot(self) -> str:
        """POST /reboot. Returns the acknowledgement text."""
        response = await self._request("POST", "/reboot")
        return str(response.json().get("status", ""))

    async def reset_wifi(self) -> str:
        """POST /wifi/reset. Returns the acknowledgement text."""
        response = await self._request("POST", "/wifi/reset")
        return str(response.json().get("status", ""))

    # ── internals ────────────────────────────────────────────────────────

    def _base_url(self) -> str:
        if self.port == 80:
            return f"http://{self.host}"
        return f"http://{self.host}:{self.port}"

    async def _request(
        self,
        method: str,
        path: str,
        *,
        json_body: Mapping[str, Any] | None = None,
    ) -> httpx.Response:
        response = await self._client.request(method, path, json=json_body)

        actual_id = response.headers.get("X-Camera-Id")
        if self.expected_id and actual_id and actual_id != self.expected_id:
            raise ApiHttpError(
                409,
                f"id mismatch: expected {self.expected_id}, got {actual_id}",
            )

        if response.status_code >= 400:
            # Errors are JSON: {"error":"unknown_key"}. Surface the code alone
            # when the body is that shape, so callers compare one word.
            code = response.text
            try:
                payload = response.json()
            except ValueError:
                payload = None
            if isinstance(payload, dict) and "error" in payload:
                code = str(payload["error"])
            raise ApiHttpError(response.status_code, code)

        return response
