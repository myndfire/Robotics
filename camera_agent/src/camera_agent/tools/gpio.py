"""GPIO pin control tools for the ESP32-S3 ApiBLE firmware.

Wraps the HC00 HardwareControl service in
:class:`embedded_system_services.api_ble.ApiBleClient`.

The tools are deliberately separate:

- ``configure_pin`` — set a pin mode (``out``, ``in``, ``ain``)
- ``set_pin`` — drive a digital output pin
- ``read_pin`` — read a configured digital/analog input pin
- ``set_pin_timed`` — set a pin for a duration, then drive an explicit final value
- ``set_device`` / ``set_device_timed`` — named-device helpers

``set_device`` and ``set_device_timed`` are driven by
``CAMERA_AGENT_GPIO_DEVICES`` so requests such as "turn motor on" map to a
known pin without the model guessing:

    CAMERA_AGENT_GPIO_DEVICES={"motor":{"pin":14,"active_high":true}}

On the nulllaborg ESP32-S3-CAM, GPIO 0 is the BOOT strap, GPIO 3 is the
flash LED, GPIO 4-13/15-18 belong to the camera, GPIO 19-20 are USB, and
GPIO 38-40 are the TF card. Those pins are rejected for named devices.
"""

from __future__ import annotations

import json
import math
import os
from typing import Literal

from pydantic_ai import RunContext

from embedded_system_services.api_ble import ApiBleClient

from camera_agent.ble import BleSession
from camera_agent.tools._debug import log_tool_call

_VALID_MODES = ("out", "in", "ain")
_RESERVED_PINS = frozenset(
    {0, 3, *range(4, 14), *range(15, 21), *range(38, 41), 45, 46}
)


def _validate_pin(pin: int) -> int | None:
    """Return a valid pin number, or None when out of range."""
    try:
        value = int(pin)
    except (TypeError, ValueError):
        return None
    return value if 0 <= value <= 255 else None


def _validate_level(value: int) -> int | None:
    """Return 0 or 1, or None when the level is invalid."""
    try:
        level = int(value)
    except (TypeError, ValueError):
        return None
    return level if level in (0, 1) else None


def _validate_duration(duration_sec: float) -> float | None:
    """Return a finite positive duration, or None."""
    try:
        duration = float(duration_sec)
    except (TypeError, ValueError):
        return None
    if not math.isfinite(duration) or duration <= 0:
        return None
    return duration


def load_device_map() -> dict[str, dict]:
    """Load named GPIO devices from CAMERA_AGENT_GPIO_DEVICES.

    Returns:
        dict[str, dict]: Device name to ``{"pin", "active_high",
        "description"}`` mapping. Empty when the variable is unset.

    Raises:
        ValueError: When the variable is not valid JSON or a device entry is
            malformed, so misconfiguration fails at startup instead of
            driving the wrong pin.
    """
    raw = os.getenv("CAMERA_AGENT_GPIO_DEVICES", "").strip()
    if not raw:
        return {}

    try:
        data = json.loads(raw)
    except json.JSONDecodeError as exc:
        raise ValueError(
            f"CAMERA_AGENT_GPIO_DEVICES is not valid JSON: {exc}"
        ) from exc

    if not isinstance(data, dict):
        raise ValueError("CAMERA_AGENT_GPIO_DEVICES must be a JSON object")

    devices: dict[str, dict] = {}
    for name, spec in data.items():
        if not isinstance(spec, dict):
            raise ValueError(f"GPIO device '{name}' must be a JSON object")

        pin = spec.get("pin")
        if not isinstance(pin, int) or not 0 <= pin <= 255:
            raise ValueError(
                f"GPIO device '{name}' requires an integer 'pin' between 0 and 255"
            )
        if pin in _RESERVED_PINS:
            raise ValueError(
                f"GPIO device '{name}' uses reserved pin {pin} "
                "(BOOT, flash LED, camera, USB, TF card, or strap)"
            )

        active_high = spec.get("active_high", True)
        if not isinstance(active_high, bool):
            raise ValueError(
                f"GPIO device '{name}' active_high must be true or false"
            )

        devices[name] = {
            "pin": pin,
            "active_high": active_high,
            "description": str(spec.get("description", "")).strip(),
        }

    return devices


def describe_devices() -> str:
    """Build the system-prompt section describing known GPIO devices.

    Returns:
        str: A ``Known GPIO devices:`` block listing configured devices, or a
        note that no named devices are configured.
    """
    devices = load_device_map()
    if not devices:
        return (
            "Known GPIO devices: none configured. For a named device, ask "
            "the user which pin and mode to use."
        )

    lines = ["Known GPIO devices:"]
    for name, spec in sorted(devices.items()):
        polarity = "active-high" if spec["active_high"] else "active-low"
        detail = f", {spec['description']}" if spec["description"] else ""
        lines.append(f"- {name}: GPIO {spec['pin']}, {polarity}{detail}")
    return "\n".join(lines)


def _level_for(on: bool, active_high: bool) -> int:
    """Map a logical on/off state to an electrical level."""
    return 1 if bool(on) == active_high else 0


async def _set_pin(client: ApiBleClient, pin: int, value: int) -> tuple[bool, str]:
    result = await client.gpio.set(pin, value)
    if not result.ok:
        return False, f"GPIO {pin} write failed: {result.error or 'unknown error'}"
    return True, f"GPIO {pin} set to {value}"


async def _set_pin_timed(
    client: ApiBleClient,
    pin: int,
    value: int,
    duration_sec: float,
    final_value: int,
) -> tuple[bool, str]:
    result = await client.gpio.set_timed(
        pin=pin,
        value=value,
        duration_sec=duration_sec,
        final_value=final_value,
    )
    if not result.ok:
        return False, f"GPIO {pin} timed set failed: {result.error or 'unknown error'}"
    return (
        True,
        f"GPIO {pin} set to {value} for {duration_sec:g}s; "
        f"the device will set it to {final_value} afterward.",
    )


@log_tool_call
async def configure_pin(
    ctx: RunContext[BleSession],
    pin: int,
    mode: Literal["out", "in", "ain"] = "out",
) -> str:
    """Configure an ESP32-S3 GPIO pin mode.

    Use this before reading a pin. ``set_pin`` configures a pin as an output
    automatically, so an explicit call is only needed for inputs or when
    changing an existing pin's mode.

    Args:
        pin: GPIO number (0-255).
        mode: "out" for digital output, "in" for digital input, "ain" for
            analog input. Default: "out".

    Returns:
        str: Confirmation or a validation error.
    """
    pin_number = _validate_pin(pin)
    if pin_number is None:
        return "pin must be an integer between 0 and 255"

    mode_name = str(mode).lower().strip()
    if mode_name not in _VALID_MODES:
        return "mode must be one of: out, in, ain"

    async with ctx.deps.session() as client:
        result = await client.gpio.set_mode(pin_number, mode_name)

    if not result.ok:
        return f"GPIO {pin_number} mode change failed: {result.error or 'unknown error'}"
    return f"GPIO {pin_number} configured as {mode_name}"


@log_tool_call
async def set_pin(
    ctx: RunContext[BleSession],
    pin: int,
    value: int,
) -> str:
    """Drive an ESP32-S3 GPIO output pin HIGH or LOW.

    The pin is configured as a digital output before writing, so the write
    takes effect even when the pin was previously unconfigured or an input.

    Args:
        pin: GPIO number (0-255).
        value: 1 for HIGH, 0 for LOW.

    Returns:
        str: Confirmation or a validation error.
    """
    pin_number = _validate_pin(pin)
    if pin_number is None:
        return "pin must be an integer between 0 and 255"

    pin_value = _validate_level(value)
    if pin_value is None:
        return "value must be 0 or 1"

    async with ctx.deps.session() as client:
        _, message = await _set_pin(client, pin_number, pin_value)
    return message


@log_tool_call
async def read_pin(
    ctx: RunContext[BleSession],
    pin: int,
) -> str:
    """Read an ESP32-S3 GPIO pin value.

    The pin must already be configured with ``configure_pin``: use "in" for a
    digital read or "ain" for an analog read.

    Args:
        pin: GPIO number (0-255).

    Returns:
        str: The pin value, or an explanation when it is not configured.
    """
    pin_number = _validate_pin(pin)
    if pin_number is None:
        return "pin must be an integer between 0 and 255"

    async with ctx.deps.session() as client:
        result = await client.gpio.get(pin_number)

    if not result.ok:
        if result.error == "not_configured":
            return (
                f"GPIO {pin_number} is not configured. "
                "Call configure_pin first with mode 'in' or 'ain'."
            )
        return f"GPIO {pin_number} read failed: {result.error or 'unknown error'}"
    return f"GPIO {pin_number} = {result.value}"


@log_tool_call
async def set_pin_timed(
    ctx: RunContext[BleSession],
    pin: int,
    value: int,
    duration_sec: float,
    final_value: int,
) -> str:
    """Set a GPIO pin for a duration, then drive an explicit final value.

    Use this for requests such as:
      - "set GPIO 14 low for 5 seconds then high"
        -> pin=14, value=0, duration_sec=5, final_value=1
      - "set GPIO 14 high for 2 seconds then low"
        -> pin=14, value=1, duration_sec=2, final_value=0

    The device owns the timer, so the command returns immediately. The final
    value is required; if the user does not specify it, ask before calling.

    Args:
        pin: GPIO number (0-255).
        value: Temporary electrical level, 0 or 1.
        duration_sec: Seconds to hold the temporary level. Must be positive.
        final_value: Final electrical level after the duration, 0 or 1.

    Returns:
        str: Confirmation that the timed set was accepted.
    """
    pin_number = _validate_pin(pin)
    if pin_number is None:
        return "pin must be an integer between 0 and 255"

    pin_value = _validate_level(value)
    if pin_value is None:
        return "value must be 0 or 1"

    final_level = _validate_level(final_value)
    if final_level is None:
        return "final_value must be 0 or 1"

    duration = _validate_duration(duration_sec)
    if duration is None:
        return "duration_sec must be a finite positive number"

    async with ctx.deps.session() as client:
        _, message = await _set_pin_timed(
            client, pin_number, pin_value, duration, final_level
        )
    return message


@log_tool_call
async def set_device(
    ctx: RunContext[BleSession],
    name: str,
    on: bool,
) -> str:
    """Turn a named GPIO device on or off.

    Known devices are configured in CAMERA_AGENT_GPIO_DEVICES, for example:

        {"motor":{"pin":14,"active_high":true}}

    Use this for requests such as "turn the motor on" or "turn the motor
    off". The configured pin is set as an output and driven according to the
    device's active-high/active-low setting. For an unknown device, ask the
    user which pin and polarity to use rather than guessing.

    Args:
        name: Device name from CAMERA_AGENT_GPIO_DEVICES, e.g. "motor".
        on: True to turn the device on, False to turn it off.

    Returns:
        str: Confirmation or an explanation of the unknown device.
    """
    devices = load_device_map()
    spec = devices.get(name)
    if spec is None:
        known = ", ".join(sorted(devices)) or "none configured"
        return f"Unknown device '{name}'. Known devices: {known}."

    pin = spec["pin"]
    is_on = bool(on)
    value = _level_for(is_on, spec["active_high"])

    async with ctx.deps.session() as client:
        ok, message = await _set_pin(client, pin, value)

    if not ok:
        return message
    state = "on" if is_on else "off"
    return f"{name} turned {state} (GPIO {pin} = {value})"


@log_tool_call
async def set_device_timed(
    ctx: RunContext[BleSession],
    name: str,
    on: bool,
    duration_sec: float,
    final_on: bool,
) -> str:
    """Set a named device for a duration, then drive an explicit final state.

    Use this for requests such as:
      - "turn the motor on for 5 seconds then off"
        -> name="motor", on=True, duration_sec=5, final_on=False
      - "turn the motor off for 5 seconds then on"
        -> name="motor", on=False, duration_sec=5, final_on=True

    The device owns the timer, so the command returns immediately. The final
    state is required; if the user does not specify it, ask before calling.

    Args:
        name: Device name from CAMERA_AGENT_GPIO_DEVICES.
        on: Temporary logical state, True for on.
        duration_sec: Seconds to hold the temporary state. Must be positive.
        final_on: Final logical state after the duration.

    Returns:
        str: Confirmation that the timed set was accepted.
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

    async with ctx.deps.session() as client:
        ok, message = await _set_pin_timed(
            client, pin, value, duration, final_value
        )

    if not ok:
        return message

    state = "on" if on else "off"
    final_state = "on" if final_on else "off"
    return (
        f"{name} turned {state} for {duration:g}s; "
        f"the device will turn it {final_state} afterward (GPIO {pin})."
    )
