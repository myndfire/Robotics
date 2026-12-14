#!/usr/bin/env python3
"""Live check against a real ApiHTTP camera.

One script, no framework, no fakes. It talks to the board over Wi-Fi through
the same tools the agent uses, prints one PASS/FAIL line per check, and exits
non-zero if anything failed.

Run from camera_agent/:

    CAMERA_AGENT_HTTP_HOST=192.168.1.16 uv run python tests/live_check.py

What it touches:
    - camera settings: captures apply the agent's exposure defaults; the check
      changes quality and then restores every setting it found
    - the flash LED: held on briefly, then turned off
    - GPIO 40: set high, read, set low. Put back to LOW even on failure.
    - GPIO 3: a write that must be rejected because the camera owns it

GPIO pin: override with CAMERA_AGENT_GPIO_TEST_PIN if 40 is not free on your
board. Camera settings are not changed, so there is nothing to restore there.
"""

from __future__ import annotations

import asyncio
import os
import sys
import tempfile
from pathlib import Path
from types import SimpleNamespace

from camera_agent.http import HttpDevice
from camera_agent.tools.capture_http import (
    take_picture_http,
    take_picture_with_flash_http,
)
from camera_agent.tools.gpio_http import read_pin_http, set_pin_http
from camera_agent.tools.settings_http import (
    get_camera_settings_http,
    set_camera_settings_http,
    set_flash_http,
)

TEST_PIN = int(os.getenv("CAMERA_AGENT_GPIO_TEST_PIN", "40"))
RESERVED_PIN = 3          # flash LED; ApiHTTP reserves every camera pin

_failures: list[str] = []


def check(name: str, ok: bool, detail: str) -> None:
    """Print one result line and remember a failure."""
    print(f"{'PASS' if ok else 'FAIL'}  {name}: {detail}")
    if not ok:
        _failures.append(name)


async def run(device: HttpDevice) -> None:
    ctx = SimpleNamespace(deps=device)

    async with device.session() as client:
        info = await client.info()
        original = await client.settings()      # restored in the finally below
    check("info", bool(info.id), f"id={info.id} ip={info.ip}")

    try:
        with tempfile.TemporaryDirectory() as tmp:
            photo = Path(tmp) / "live.jpg"
            await take_picture_http(ctx, str(photo))
            data = photo.read_bytes() if photo.exists() else b""
            is_jpeg = data.startswith(b"\xff\xd8") and data.endswith(b"\xff\xd9")
            check("capture", is_jpeg, f"{len(data)} bytes at {photo}")

            flash = Path(tmp) / "flash.jpg"
            await take_picture_with_flash_http(ctx, str(flash))
            data = flash.read_bytes() if flash.exists() else b""
            check("flash capture", data.startswith(b"\xff\xd8"), f"{len(data)} bytes")

        high = await set_pin_http(ctx, TEST_PIN, 1)
        check("gpio high", "set to 1" in high, high)

        read = await read_pin_http(ctx, TEST_PIN)
        check("gpio read", read.endswith("= 1"), read)

        low = await set_pin_http(ctx, TEST_PIN, 0)
        check("gpio low", "set to 0" in low, low)

        reserved = await set_pin_http(ctx, RESERVED_PIN, 1)
        check("reserved pin", "pin_reserved" in reserved, reserved)

        new_quality = 11 if original.quality != 11 else 13
        await set_camera_settings_http(ctx, quality=new_quality)
        text = await get_camera_settings_http(ctx)
        check("settings change", f"quality={new_quality}" in text, text)

        on = await set_flash_http(ctx, True)
        check("flash on", "ON" in on, on)

        off = await set_flash_http(ctx, False)
        check("flash off", "OFF" in off, off)
    finally:
        # Put every camera setting back the way it was found: the captures and
        # the settings check above both change the board's stored values.
        await set_camera_settings_http(ctx, **original.to_dict())
        async with device.session() as client:
            restored = await client.settings()
        check(
            "settings restored",
            restored == original,
            f"quality={restored.quality} aec={restored.aec} "
            f"shutter={restored.shutter} gain={restored.gain}",
        )


async def main() -> int:
    host = os.getenv("CAMERA_AGENT_HTTP_HOST")
    if not host:
        print(
            "CAMERA_AGENT_HTTP_HOST is not set.\n"
            "Point it at the camera, for example:\n"
            "  CAMERA_AGENT_HTTP_HOST=192.168.1.16 uv run python tests/live_check.py",
            file=sys.stderr,
        )
        return 1

    print(f"Live check against http://{host}/")
    device = HttpDevice()
    ctx = SimpleNamespace(deps=device)
    try:
        await run(device)
    except Exception as exc:                      # a dropped link is a failure
        check("connection", False, f"{type(exc).__name__}: {exc}")
    finally:
        # Leave the board safe even when a check above failed.
        try:
            await set_pin_http(ctx, TEST_PIN, 0)
        except Exception:
            pass
        try:
            await set_flash_http(ctx, False)
        except Exception:
            pass
        await device.close()

    print()
    if _failures:
        print(f"{len(_failures)} failed: {', '.join(_failures)}")
        return 1
    print("All checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
