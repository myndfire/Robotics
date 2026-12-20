"""HTTP GPIO tools (ApiHTTP firmware).

Separate from ``tools/gpio.py`` (BLE) on purpose: both can be registered later
by an MCP server so the model chooses a transport. Names carry ``_http`` so
the two sets never collide.

The device side is identical: ApiHTTP serves the same HC00 command vocabulary
from ``POST /gpio/command``, through the same GpioCommand parser the BLE
service uses. Validation and the named-device map are shared with the BLE
tools, because they are host-side concerns, not transport concerns.
"""

from __future__ import annotations

from typing import Literal

from pydantic_ai import RunContext

from camera_agent.http import HttpDevice, format_camera_error
from camera_agent.tools._debug import log_tool_call
from camera_agent.tools.gpio import (
    _level_for,
    _validate_duration,
    _validate_level,
    _validate_pin,
    load_device_map,
)

_VALID_MODES = ("out", "in", "ain")


@log_tool_call
async def configure_pin_http(
    ctx: RunContext[HttpDevice],
    pin: int,
    mode: Literal["out", "in", "ain"] = "out",
) -> str:
    """Configure a GPIO pin mode over Wi-Fi.

    Use this before reading a pin. ``set_pin_http`` configures an output
    automatically, so this is only needed for inputs or mode changes.

    Args:
        pin: GPIO number (0-255).
        mode: "out", "in" or "ain". Default: "out".

    Returns:
        str: Confirmation or a validation error.
    """
    pin_number = _validate_pin(pin)
    if pin_number is None:
        return "pin must be an integer between 0 and 255"
    mode_name = str(mode).lower().strip()
    if mode_name not in _VALID_MODES:
        return "mode must be one of: out, in, ain"

    try:
        async with ctx.deps.session() as client:
            result = await client.gpio.set_mode(pin_number, mode_name)
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    if not result.ok:
        return f"GPIO {pin_number} mode change failed: {result.error or 'unknown error'}"
    return f"GPIO {pin_number} configured as {mode_name}"


@log_tool_call
async def set_pin_http(
    ctx: RunContext[HttpDevice],
    pin: int,
    value: int,
) -> str:
    """Drive a GPIO output HIGH or LOW over Wi-Fi.

    Args:
        pin: GPIO number (0-255).
        value: 1 for HIGH, 0 for LOW.

    Returns:
        str: Confirmation or a validation error.
    """
    pin_number = _validate_pin(pin)
    if pin_number is None:
        return "pin must be an integer between 0 and 255"
    level = _validate_level(value)
    if level is None:
        return "value must be 0 or 1"

    try:
        async with ctx.deps.session() as client:
            result = await client.gpio.set(pin_number, level)
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    if not result.ok:
        return f"GPIO {pin_number} write failed: {result.error or 'unknown error'}"
    return f"GPIO {pin_number} set to {level}"


@log_tool_call
async def read_pin_http(
    ctx: RunContext[HttpDevice],
    pin: int,
) -> str:
    """Read a GPIO pin over Wi-Fi.

    Configure the pin first: ``configure_pin_http`` with "in" for a digital
    read or "ain" for an analog read.

    Args:
        pin: GPIO number (0-255).

    Returns:
        str: The value, or an explanation when the pin is not configured.
    """
    pin_number = _validate_pin(pin)
    if pin_number is None:
        return "pin must be an integer between 0 and 255"

    try:
        async with ctx.deps.session() as client:
            result = await client.gpio.get(pin_number)
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    if not result.ok:
        if result.error == "not_configured":
            return (
                f"GPIO {pin_number} is not configured. "
                "Call configure_pin_http first with mode 'in' or 'ain'."
            )
        return f"GPIO {pin_number} read failed: {result.error or 'unknown error'}"
    return f"GPIO {pin_number} = {result.value}"


@log_tool_call
async def set_pin_timed_http(
    ctx: RunContext[HttpDevice],
    pin: int,
    value: int,
    duration_sec: float,
    final_value: int,
) -> str:
    """Set a pin for a duration, then drive an explicit final level.

    Use one call for the whole action, e.g. "set GPIO 14 low for 5 seconds then
    high" -> pin=14, value=0, duration_sec=5, final_value=1. The ESP32 owns the
    timer, so this returns immediately.

    Args:
        pin: GPIO number.
        value: Temporary level, 0 or 1.
        duration_sec: Seconds to hold it; must be positive.
        final_value: Level applied after the duration, 0 or 1.

    Returns:
        str: Confirmation or a validation error.
    """
    pin_number = _validate_pin(pin)
    if pin_number is None:
        return "pin must be an integer between 0 and 255"
    level = _validate_level(value)
    if level is None:
        return "value must be 0 or 1"
    final_level = _validate_level(final_value)
    if final_level is None:
        return "final_value must be 0 or 1"
    duration = _validate_duration(duration_sec)
    if duration is None:
        return "duration_sec must be a finite positive number"

    try:
        async with ctx.deps.session() as client:
            result = await client.gpio.set_timed(
                pin=pin_number,
                value=level,
                duration_sec=duration,
                final_value=final_level,
            )
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    if not result.ok:
        return f"GPIO {pin_number} timed set failed: {result.error or 'unknown error'}"
    return (
        f"GPIO {pin_number} set to {level} for {duration:g}s; "
        f"the device will set it to {final_level} afterward."
    )


@log_tool_call
async def set_device_http(
    ctx: RunContext[HttpDevice],
    name: str,
    on: bool,
) -> str:
    """Turn a named GPIO device on or off over Wi-Fi.

    Devices come from CAMERA_AGENT_GPIO_DEVICES, e.g.
    ``{"motor":{"pin":14,"active_high":true}}``. For an unknown name, ask the
    user for the pin and polarity rather than guessing.

    Args:
        name: Device name from the map.
        on: True for on, False for off.

    Returns:
        str: Confirmation or an explanation of the unknown device.
    """
    devices = load_device_map()
    spec = devices.get(name)
    if spec is None:
        known = ", ".join(sorted(devices)) or "none configured"
        return f"Unknown device '{name}'. Known devices: {known}."

    pin = spec["pin"]
    value = _level_for(bool(on), spec["active_high"])

    try:
        async with ctx.deps.session() as client:
            result = await client.gpio.set(pin, value)
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    if not result.ok:
        return f"GPIO {pin} write failed: {result.error or 'unknown error'}"
    return f"{name} turned {'on' if on else 'off'} (GPIO {pin} = {value})"


@log_tool_call
async def set_device_timed_http(
    ctx: RunContext[HttpDevice],
    name: str,
    on: bool,
    duration_sec: float,
    final_on: bool,
) -> str:
    """Set a named device for a duration, then to an explicit final state.

    The final state is required; if the user does not state it, ask before
    calling. The ESP32 owns the timer, so this returns immediately.

    Args:
        name: Device name from CAMERA_AGENT_GPIO_DEVICES.
        on: Temporary logical state.
        duration_sec: Seconds to hold it; must be positive.
        final_on: Logical state after the duration.

    Returns:
        str: Confirmation or an explanation of the unknown device.
    """
    devices = load_device_map()
    spec = devices.get(name)
    if spec is None:
        known = ", ".join(sorted(devices)) or "none configured"
        return f"Unknown device '{name}'. Known devices: {known}."

    duration = _validate_duration(duration_sec)
    if duration is None:
        return "duration_sec must be a finite positive number"

    pin = spec["pin"]
    value = _level_for(bool(on), spec["active_high"])
    final_value = _level_for(bool(final_on), spec["active_high"])

    try:
        async with ctx.deps.session() as client:
            result = await client.gpio.set_timed(
                pin=pin,
                value=value,
                duration_sec=duration,
                final_value=final_value,
            )
    except Exception as exc:
        return format_camera_error(ctx.deps, exc)

    if not result.ok:
        return f"{name} timed set failed: {result.error or 'unknown error'}"
    return (
        f"{name} turned {'on' if on else 'off'} for {duration:g}s; "
        f"the device will turn it {'on' if final_on else 'off'} afterward."
    )
