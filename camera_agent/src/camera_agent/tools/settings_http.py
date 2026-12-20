"""HTTP camera settings tools (ApiHTTP firmware).

Four tools that let the model inspect and change the camera without touching
the firmware directly:

- ``get_camera_settings_http`` — read all fourteen settings
- ``set_camera_settings_http`` — change only the fields the user mentioned
- ``reset_camera_settings_http`` — stage factory values for the next boot
- ``set_flash_http`` — hold the LED on or turn it off

Changes are written to NVS by the firmware, so they survive a reboot. Only the
fields passed by the model are sent; everything else keeps its current value.
"""

from __future__ import annotations

from typing import Any, Literal

from pydantic_ai import RunContext

from camera_agent.http import HttpDevice, format_camera_error
from camera_agent.tools._debug import log_tool_call


def _as_text(settings: Any) -> str:
    """Render CameraSettings as one readable line."""
    pairs = settings.to_dict()
    return ", ".join(
        f"{key}={str(value).lower() if isinstance(value, bool) else value}"
        for key, value in pairs.items()
    )


@log_tool_call
async def get_camera_settings_http(ctx: RunContext[HttpDevice]) -> str:
    """Read the current camera settings.

    Use this before changing something when the user asks what the settings
    are, or when you need to know the current value to restore it later.

    Returns:
        str: All fourteen settings, e.g.
        "size=qvga, quality=20, brightness=0, ..., flash_shutter=800"
    """
    try:
        async with ctx.deps.session() as client:
            settings = await client.settings()
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)
    return _as_text(settings)


@log_tool_call
async def set_camera_settings_http(
    ctx: RunContext[HttpDevice],
    size: str | None = None,
    quality: int | None = None,
    brightness: int | None = None,
    contrast: int | None = None,
    saturation: int | None = None,
    effect: int | None = None,
    vflip: bool | None = None,
    hflip: bool | None = None,
    wb: Literal["auto", "sunny", "cloudy", "office", "home"] | None = None,
    aec: bool | None = None,
    shutter: int | None = None,
    gain: int | None = None,
    flash_gain: int | None = None,
    flash_shutter: int | None = None,
) -> str:
    """Change one or more camera settings.

    Pass only the fields the user asked about; every other setting keeps its
    current value. The firmware applies the change immediately and stores it in
    NVS, so it survives a reboot. Take the photo *after* this tool returns.

    Common translations:
        "brighter"            -> brightness=1 or 2
        "darker"              -> brightness=-1 or -2
        "sharper/more detail" -> lower quality (e.g. 12) and/or larger size
        "smaller file/faster" -> higher quality (e.g. 30) and/or smaller size
        "less motion blur"    -> aec=False, lower shutter, higher gain
        "black and white"     -> effect=2

    Args:
        size: Frame size name, e.g. "qvga", "vga", "hd". Case-insensitive.
        quality: 0 (best, largest) to 63 (smallest).
        brightness: -2 to 2.
        contrast: -2 to 2.
        saturation: -2 to 2.
        effect: 0 off, 1 negative, 2 black and white, 3 red, 4 green,
            5 blue, 6 sepia.
        vflip: Flip the image vertically.
        hflip: Mirror the image horizontally.
        wb: White balance preset.
        aec: Automatic exposure on/off. Turn off to use shutter and gain.
        shutter: Manual exposure 0-1200 when aec is off.
        gain: Manual sensor gain 0-30 when aec is off.
        flash_gain: Gain used while the flash is on, 0-30.
        flash_shutter: Exposure used while the flash is on, 0-1200.

    Returns:
        str: What changed and the complete current settings, or the camera's
        rejection reason.
    """
    changes = {
        key: value
        for key, value in {
            "size": size,
            "quality": quality,
            "brightness": brightness,
            "contrast": contrast,
            "saturation": saturation,
            "effect": effect,
            "vflip": vflip,
            "hflip": hflip,
            "wb": wb,
            "aec": aec,
            "shutter": shutter,
            "gain": gain,
            "flash_gain": flash_gain,
            "flash_shutter": flash_shutter,
        }.items()
        if value is not None
    }

    if not changes:
        return "No settings were given; nothing changed."

    try:
        async with ctx.deps.session() as client:
            updated = await client.update_settings(**changes)
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    changed = ", ".join(
        f"{key}={str(value).lower() if isinstance(value, bool) else value}"
        for key, value in changes.items()
    )
    return (
        f"Changed {changed}. Stored in NVS; it survives a reboot.\n"
        f"Current: {_as_text(updated)}"
    )


@log_tool_call
async def reset_camera_settings_http(ctx: RunContext[HttpDevice]) -> str:
    """Stage the factory camera settings without changing the current image.

    Use this only when the user asks to reset the camera to factory settings.
    The firmware writes the factory values to NVS but leaves the running camera
    alone; they take effect at the next reboot.

    Returns:
        str: Confirmation with the staged values and the reboot note.
    """
    try:
        async with ctx.deps.session() as client:
            reply = await client.store_factory_settings()
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    stored = reply.get("factory_settings", {})
    staged = ", ".join(f"{k}={v}" for k, v in stored.items())
    return (
        "Factory settings staged (nothing changed on the running camera). "
        "They take effect after the next reboot.\n"
        f"Staged: {staged}"
    )


@log_tool_call
async def set_flash_http(ctx: RunContext[HttpDevice], on: bool) -> str:
    """Hold the camera flash LED on or turn it off.

    Use this only when the user asks to turn the light on and keep it on, for
    example "keep the flash on while I take three photos". For a single photo
    with the flash, call ``take_picture_with_flash_http`` instead; it lights the
    LED, captures and turns it off in one request.

    Args:
        on: True to hold the flash on, False to turn it off.

    Returns:
        str: Confirmation or the camera's error.
    """
    command = "flash_on" if on else "flash_off"
    try:
        async with ctx.deps.session() as client:
            await client.command(command)
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    if on:
        return "Flash is ON and stays lit until set_flash_http(on=False)."
    return "Flash is OFF."
