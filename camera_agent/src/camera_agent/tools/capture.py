"""BLE camera capture tools.

The tools are deliberately separate:

- ``take_picture`` — one normal photo
- ``take_pictures`` — a timed series of normal photos
- ``take_picture_with_flash`` — one photo with the flash LED

All tools wrap :class:`embedded_system_services.api_ble.ApiBleClient`.
Normal captures use the firmware's plain snapshot command. Flash captures
use the firmware's atomic ``flash_snapshot`` command, which owns flash
enable, exposure settling, frame copy, and flash disable.

The model must choose the flash tool only when the user explicitly asks
for flash, and must use ``take_pictures`` when the user asks for multiple
photos or a delay.
"""

import os

from pydantic_ai import RunContext

from camera_agent.ble import BleSession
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
DEFAULT_BLE_MTU = int(os.getenv("CAMERA_AGENT_BLE_MTU", "517"))
DEFAULT_CHUNK_DELAY_MS = int(os.getenv("CAMERA_AGENT_CHUNK_DELAY_MS", "2"))


def _build_settings(
    *,
    shutter: int | None,
    gain: int | None,
    aec: str | None,
    ble_mtu: int,
    chunk_delay_ms: int,
    quality: int | None,
) -> dict:
    """Build one CA02 settings payload from only the supplied values."""
    settings: dict = {
        "ble_mtu": ble_mtu,
        "chunk_delay_ms": chunk_delay_ms,
    }
    if aec is not None:
        settings["aec"] = aec
    if shutter is not None:
        settings["shutter"] = shutter
    if gain is not None:
        settings["gain"] = gain
    if quality is not None:
        settings["quality"] = quality
    return settings


@log_tool_call
async def take_picture(
    ctx: RunContext[BleSession],
    output_path: str = "snapshot.jpg",
    *,
    shutter: int | None = DEFAULT_SHUTTER,
    gain: int | None = DEFAULT_GAIN,
    aec: str | None = DEFAULT_AEC,
    ble_mtu: int = DEFAULT_BLE_MTU,
    chunk_delay_ms: int = DEFAULT_CHUNK_DELAY_MS,
    quality: int | None = None,
) -> str:
    """Take a normal photo using the ESP32-S3 BLE camera.

    This tool never uses the flash. Use ``take_picture_with_flash`` only
    when the user explicitly asks for flash, and ``take_pictures`` when the
    user asks for multiple photos or a delay.

    With no exposure arguments, the stored NVS settings are used unchanged.
    Explicit exposure values and the BLE throughput knobs are persisted in
    firmware NVS and carry across captures. Defaults can be tuned via
    CAMERA_AGENT_* env vars and overridden per-call through the keyword args.

    This tool does NOT describe the photo. To describe it, call
    ``describe_picture`` with the returned file path.

    Args:
        output_path: File path to save the JPEG image. Default: snapshot.jpg
        shutter: Exposure value (lower = shorter exposure = less motion
            blur, but darker). None leaves the stored value alone.
        gain: Sensor gain/ISO to brighten short exposures (higher =
            brighter but noisier). None leaves the stored value alone.
        aec: Auto-exposure mode ("on"/"off"). None leaves the stored value
            alone.
        ble_mtu: Local ATT MTU cap (23-517). Default: 517.
        chunk_delay_ms: Delay between BLE notify chunks. Lower = faster
            transfer. Default: 2.
        quality: JPEG quality (0-63). When None (default), the firmware's
            persisted value is left unchanged.

    Returns:
        str: Confirmation message with file path and size in bytes.
             Example: "Photo saved to snapshot.jpg (4521 bytes)"
    """
    settings = _build_settings(
        shutter=shutter,
        gain=gain,
        aec=aec,
        ble_mtu=ble_mtu,
        chunk_delay_ms=chunk_delay_ms,
        quality=quality,
    )

    async with ctx.deps.session() as client:
        await client.set_camera_settings(**settings)
        info = await client.capture(output_path)

    size = info.get("size", "unknown")
    return f"Photo saved to {output_path} ({size} bytes)"


@log_tool_call
async def take_pictures(
    ctx: RunContext[BleSession],
    count: int,
    interval_sec: float = 1.0,
    output_prefix: str = "photo",
    *,
    shutter: int | None = DEFAULT_SHUTTER,
    gain: int | None = DEFAULT_GAIN,
    aec: str | None = DEFAULT_AEC,
    ble_mtu: int = DEFAULT_BLE_MTU,
    chunk_delay_ms: int = DEFAULT_CHUNK_DELAY_MS,
    quality: int | None = None,
) -> str:
    """Take multiple normal photos with a delay between captures.

    Use this tool when the user asks for more than one normal photo or
    specifies an interval, for example "take 3 photos with 3 seconds
    between them". Do not call ``take_picture`` repeatedly for a series.
    This tool never uses the flash.

    The shared BLE session is used for the whole series. The camera settings
    are applied once, then ``ApiBleClient.stream()`` captures the requested
    number of photos and sleeps between completed captures. There is no
    delay after the final photo.

    This tool does NOT describe the photos. To describe one, call
    ``describe_picture`` with its returned file path.

    Args:
        count: Number of photos to capture. Must be at least 1.
        interval_sec: Seconds to wait between completed captures. Must be
            non-negative. Default: 1.0.
        output_prefix: Filename prefix; files are saved as
            ``<prefix>1.jpg``, ``<prefix>2.jpg``, etc. Default: "photo".
        shutter: Exposure value (lower = shorter exposure = less motion
            blur, but darker). None leaves the stored value alone.
        gain: Sensor gain/ISO to brighten short exposures (higher =
            brighter but noisier). None leaves the stored value alone.
        aec: Auto-exposure mode ("on"/"off"). None leaves the stored value
            alone.
        ble_mtu: Local ATT MTU cap (23-517). Default: 517.
        chunk_delay_ms: Delay between BLE notify chunks. Lower = faster
            transfer. Default: 2.
        quality: JPEG quality (0-63). When None (default), the firmware's
            persisted value is left unchanged.

    Returns:
        str: Confirmation listing the saved files and sizes.
    """
    if count < 1:
        return "count must be at least 1"
    if interval_sec < 0:
        return "interval_sec must be non-negative"
    if not output_prefix or "{" in output_prefix or "}" in output_prefix:
        return "output_prefix must be non-empty and must not contain braces"

    settings = _build_settings(
        shutter=shutter,
        gain=gain,
        aec=aec,
        ble_mtu=ble_mtu,
        chunk_delay_ms=chunk_delay_ms,
        quality=quality,
    )
    output_pattern = f"{output_prefix}{{}}.jpg"

    async with ctx.deps.session() as client:
        await client.set_camera_settings(**settings)
        results = await client.stream(
            count=count,
            delay_sec=interval_sec,
            output_pattern=output_pattern,
        )

    paths = [output_pattern.format(i) for i in range(1, count + 1)]
    details = []
    for path, info in zip(paths, results):
        size = info.get("size", "unknown")
        details.append(f"{path} ({size} bytes)")

    return (
        f"Captured {count} photos with {interval_sec:g}s between captures: "
        + ", ".join(details)
    )


@log_tool_call
async def take_picture_with_flash(
    ctx: RunContext[BleSession],
    output_path: str = "snapshot.jpg",
    *,
    shutter: int | None = DEFAULT_SHUTTER,
    gain: int | None = DEFAULT_GAIN,
    aec: str | None = DEFAULT_AEC,
    ble_mtu: int = DEFAULT_BLE_MTU,
    chunk_delay_ms: int = DEFAULT_CHUNK_DELAY_MS,
    quality: int | None = None,
) -> str:
    """Take a photo with the flash LED using the ESP32-S3 BLE camera.

    Use this tool ONLY when the user explicitly asks to use the flash,
    for example "take a photo with the flash" or "turn the flash on and
    take a photo". Do not use it for ordinary photos or infer flash from
    low light. For a normal photo, call ``take_picture`` instead.

    The firmware handles flash enable, exposure settling, frame capture,
    and flash disable atomically, so the host sends one BLE command.

    This tool does NOT describe the photo. To describe it, call
    ``describe_picture`` with the returned file path.

    Args:
        output_path: File path to save the JPEG image. Default: snapshot.jpg
        shutter: Exposure value used when the flash is off (lower = shorter
            exposure = less motion blur, but darker). None leaves the stored
            value alone.
        gain: Sensor gain/ISO used when the flash is off (higher = brighter
            but noisier). None leaves the stored value alone.
        aec: Auto-exposure mode used when the flash is off ("on"/"off").
            None leaves the stored value alone.
        ble_mtu: Local ATT MTU cap (23-517). Default: 517.
        chunk_delay_ms: Delay between BLE notify chunks. Lower = faster
            transfer. Default: 2.
        quality: JPEG quality (0-63). When None (default), the firmware's
            persisted value is left unchanged.

    Returns:
        str: Confirmation message with file path and size in bytes.
             Example: "Photo saved to snapshot.jpg (4521 bytes, flash on)"
    """
    settings = _build_settings(
        shutter=shutter,
        gain=gain,
        aec=aec,
        ble_mtu=ble_mtu,
        chunk_delay_ms=chunk_delay_ms,
        quality=quality,
    )

    async with ctx.deps.session() as client:
        await client.set_camera_settings(**settings)
        info = await client.capture_with_flash(output_path)

    size = info.get("size", "unknown")
    return f"Photo saved to {output_path} ({size} bytes, flash on)"
