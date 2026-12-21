"""HTTP camera capture tools (ApiHTTP firmware).

Separate from ``tools/capture.py`` on purpose: that module speaks BLE, this one
speaks HTTP. Both can exist at once, which is what lets an MCP server offer the
model a choice of transports later. Tool names carry an ``_http`` suffix so the
two sets never collide.

The three tools keep the BLE tools' user-facing semantics:

- ``take_picture_http`` — one normal photo
- ``take_pictures_http`` — a timed series
- ``take_picture_with_flash_http`` — one photo with the flash LED

Settings are applied with ``POST /camera/settings`` when explicitly passed
(and therefore saved to NVS, exactly like the BLE path). A plain capture
sends nothing and keeps the stored NVS settings. Captures use
``GET /camera/capture``; the flash variant uses ``?flash=1``, which is the
firmware's atomic capture-with-flash path.
"""

from __future__ import annotations

import asyncio
import os
from pathlib import Path
from typing import Any

from pydantic_ai import RunContext

from camera_agent.http import HttpDevice, format_camera_error
from camera_agent.tools._debug import log_tool_call


def _env_int(name: str) -> int | None:
    raw = os.getenv(name)
    return int(raw) if raw and raw.strip() else None


def _env_aec(name: str) -> str | None:
    raw = os.getenv(name)
    return raw.strip().lower() if raw and raw.strip() else None


# Only explicit env overrides are applied; otherwise stored NVS settings stay.
DEFAULT_AEC = _env_aec("CAMERA_AGENT_AEC")
DEFAULT_SHUTTER = _env_int("CAMERA_AGENT_SHUTTER")
DEFAULT_GAIN = _env_int("CAMERA_AGENT_GAIN")

_SETTINGS_KEYS = {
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
}


def _settings(
    *,
    shutter: int | None,
    gain: int | None,
    aec: str | None,
    quality: int | None,
) -> dict:
    """Build only the explicitly supplied settings. BLE knobs do not apply here."""
    payload: dict[str, Any] = {}
    if aec is not None:
        payload["aec"] = str(aec).strip().lower() in ("on", "1", "true", "yes")
    if shutter is not None:
        payload["shutter"] = shutter
    if gain is not None:
        payload["gain"] = gain
    if quality is not None:
        payload["quality"] = quality
    return payload


def _payload(
    settings: dict[str, Any] | None,
    *,
    shutter: int | None,
    gain: int | None,
    aec: str | None,
    quality: int | None,
) -> tuple[dict | None, str]:
    """Use an explicit per-shot settings object, or the legacy defaults."""
    if settings is None:
        return _settings(shutter=shutter, gain=gain, aec=aec, quality=quality), ""
    if not isinstance(settings, dict) or not settings:
        return None, "settings must be a non-empty object of camera settings"
    unknown = sorted(set(settings) - _SETTINGS_KEYS)
    if unknown:
        return None, f"unknown camera setting(s): {', '.join(unknown)}"
    return dict(settings), ""


def _write(path: str, data: bytes) -> int:
    """Save one JPEG and return its size."""
    Path(path).write_bytes(data)
    return len(data)


@log_tool_call
async def take_picture_http(
    ctx: RunContext[HttpDevice],
    output_path: str = "snapshot.jpg",
    *,
    shutter: int | None = DEFAULT_SHUTTER,
    gain: int | None = DEFAULT_GAIN,
    aec: str | None = DEFAULT_AEC,
    quality: int | None = None,
    settings: dict[str, Any] | None = None,
) -> str:
    """Take a normal photo with the ApiHTTP (Wi-Fi) camera.

    One call takes one photo, like one shutter press on a regular camera. This
    tool never uses the flash. Use ``take_picture_with_flash_http`` only when
    the user explicitly asks for flash, and ``take_pictures_http`` for repeated
    photos with the same settings and a delay.

    For a series with different settings per photo (for example different
    shutter values), call this tool once per photo with a distinct
    ``output_path`` and an explicit ``settings`` object. When ``settings`` is
    given, it is posted as-is before the capture and overrides the individual
    ``shutter``/``gain``/``aec``/``quality`` arguments.

    With no exposure arguments or settings object, the stored NVS settings
    are used unchanged. Explicit settings are stored in NVS and carry across
    captures.

    Args:
        output_path: File path for the JPEG. Use a distinct path for each photo
            in a series. Default: snapshot.jpg
        shutter: Manual exposure when aec is off (lower = less motion blur).
            None leaves the stored value alone.
        gain: Sensor gain to brighten a short exposure. None leaves the stored
            value alone.
        aec: Auto-exposure mode ("on"/"off"). None leaves the stored value alone.
        quality: JPEG quality 0-63; None leaves the stored value alone.
        settings: Explicit settings object for this shot, using any of the
            fourteen camera setting names (e.g. {"aec": false, "shutter": 100,
            "gain": 20}).

    Returns:
        str: "Photo saved to <path> (<n> bytes)"
    """
    payload, error = _payload(
        settings, shutter=shutter, gain=gain, aec=aec, quality=quality
    )
    if payload is None:
        return error

    try:
        async with ctx.deps.session() as client:
            if payload:
                await client.update_settings(**payload)
            data = await client.capture()
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    size = _write(output_path, data)
    return f"Photo saved to {output_path} ({size} bytes)"


@log_tool_call
async def take_pictures_http(
    ctx: RunContext[HttpDevice],
    count: int,
    interval_sec: float = 1.0,
    output_prefix: str = "photo",
    *,
    shutter: int | None = DEFAULT_SHUTTER,
    gain: int | None = DEFAULT_GAIN,
    aec: str | None = DEFAULT_AEC,
    quality: int | None = None,
) -> str:
    """Take several normal photos over Wi-Fi, with a delay between them.

    Files are saved as ``<prefix>1.jpg``, ``<prefix>2.jpg`` and so on, matching
    the BLE tool. There is no delay after the final photo.

    Args:
        count: Number of photos, at least 1.
        interval_sec: Seconds between completed captures, >= 0.
        output_prefix: Filename prefix; must be non-empty and brace-free.

    Returns:
        str: A confirmation listing every file and its size.
    """
    if count < 1:
        return "count must be at least 1"
    if interval_sec < 0:
        return "interval_sec must be non-negative"
    if not output_prefix or "{" in output_prefix or "}" in output_prefix:
        return "output_prefix must be non-empty and must not contain braces"

    settings = _settings(shutter=shutter, gain=gain, aec=aec, quality=quality)
    details: list[str] = []

    try:
        async with ctx.deps.session() as client:
            if settings:
                await client.update_settings(**settings)
            for index in range(1, count + 1):
                path = f"{output_prefix}{index}.jpg"
                data = await client.capture()
                details.append(f"{path} ({_write(path, data)} bytes)")
                if index < count:
                    await asyncio.sleep(interval_sec)
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    return (
        f"Captured {count} photos with {interval_sec:g}s between captures: "
        + ", ".join(details)
    )


@log_tool_call
async def take_picture_with_flash_http(
    ctx: RunContext[HttpDevice],
    output_path: str = "snapshot.jpg",
    *,
    shutter: int | None = DEFAULT_SHUTTER,
    gain: int | None = DEFAULT_GAIN,
    aec: str | None = DEFAULT_AEC,
    quality: int | None = None,
    settings: dict[str, Any] | None = None,
) -> str:
    """Take one photo with the flash LED using the ApiHTTP camera.

    Use this ONLY when the user explicitly asks for the flash. Do not infer it
    from low light. The firmware lights the LED, waits 150 ms, captures and
    turns it off in one request. One call takes one photo.

    Args:
        output_path: File path for the JPEG. Default: snapshot.jpg
        shutter, gain, aec, quality: the same settings as take_picture_http.
        settings: Explicit settings object for this shot; overrides the
            individual settings arguments when provided.

    Returns:
        str: "Photo saved to <path> (<n> bytes)"
    """
    payload, error = _payload(
        settings, shutter=shutter, gain=gain, aec=aec, quality=quality
    )
    if payload is None:
        return error

    try:
        async with ctx.deps.session() as client:
            if payload:
                await client.update_settings(**payload)
            data = await client.capture(flash=True)
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    size = _write(output_path, data)
    return f"Photo saved to {output_path} ({size} bytes)"
