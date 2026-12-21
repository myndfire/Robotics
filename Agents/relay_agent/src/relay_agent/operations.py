"""Transport-agnostic relay operations over a GPIO client.

These functions compose a GPIO client (``ApiHttpClient`` or ``ApiBleClient``,
both expose ``client.gpio``) with a :class:`RelayRegistry`. They hold no locks
and print nothing; transport adapters decide how to open a session and format
transport errors. Device errors are returned as text; transport exceptions
propagate so callers can fail fast or reconnect.
"""

from __future__ import annotations

import math

from relay_agent.relays import RelayRegistry, RelaySpec


def validate_duration(duration_sec: float) -> float | None:
    """Return a finite positive duration, or None."""
    try:
        duration = float(duration_sec)
    except (TypeError, ValueError):
        return None
    if not math.isfinite(duration) or duration <= 0:
        return None
    return duration


def parse_pin_states(raw: dict) -> dict[int, int]:
    """Extract pin -> electrical level from a gpio.state reply."""
    states: dict[int, int] = {}
    pins = raw.get("pins")
    if not isinstance(pins, list):
        return states
    for entry in pins:
        if not isinstance(entry, dict):
            continue
        pin = entry.get("pin")
        value = entry.get("value")
        if (
            isinstance(pin, int)
            and not isinstance(pin, bool)
            and isinstance(value, int)
            and not isinstance(value, bool)
        ):
            states[pin] = value
    return states


def format_relay_line(spec: RelaySpec, level: int | None) -> str:
    """Format one relay with a known electrical level."""
    detail = f" — {spec.description}" if spec.description else ""
    if level is None:
        return (
            f"- {spec.name}: unknown (GPIO {spec.pin} not reported by "
            f"gpio.state, {spec.polarity}){detail}"
        )
    state = "on" if spec.is_on(level) else "off"
    return (
        f"- {spec.name}: {state} (GPIO {spec.pin} = {level}, "
        f"{spec.polarity}){detail}"
    )


async def _describe_missing_pin(client, spec: RelaySpec) -> str:
    """Explain a relay pin that gpio.state did not report."""
    detail = f" — {spec.description}" if spec.description else ""
    result = await client.gpio.get(spec.pin)

    if result.ok and result.value is not None:
        return format_relay_line(spec, result.value)
    if result.error == "pin_reserved":
        return (
            f"- {spec.name}: unavailable (GPIO {spec.pin} is reserved by "
            f"the firmware, {spec.polarity}){detail}"
        )
    if result.error == "not_configured":
        return (
            f"- {spec.name}: not configured yet (GPIO {spec.pin} not driven "
            f"since boot; outputs boot LOW, {spec.polarity}){detail}"
        )
    return (
        f"- {spec.name}: unknown (GPIO {spec.pin} read failed: "
        f"{result.error or 'unknown error'}, {spec.polarity}){detail}"
    )


async def list_relays(client, registry: RelayRegistry) -> str:
    """List configured relays with their live on/off state."""
    if not registry:
        return registry.describe()

    result = await client.gpio.state()
    if not result.ok:
        return (
            f"Could not read live relay states: {result.error or 'unknown error'}\n"
            + registry.describe()
        )

    states = parse_pin_states(result.raw)
    lines = ["Relays:"]
    for spec in registry.sorted_specs():
        if spec.pin in states:
            lines.append(format_relay_line(spec, states[spec.pin]))
        else:
            lines.append(await _describe_missing_pin(client, spec))
    return "\n".join(lines)


async def set_relay(
    client,
    registry: RelayRegistry,
    name: str,
    on: bool,
) -> str:
    """Turn a named relay on or off."""
    spec = registry.get(name)
    if spec is None:
        return registry.unknown_message(name)

    is_on = bool(on)
    level = spec.level_for(is_on)
    result = await client.gpio.set(spec.pin, level)
    if not result.ok:
        return (
            f"{name} failed: GPIO {spec.pin} write failed: "
            f"{result.error or 'unknown error'}"
        )
    state = "on" if is_on else "off"
    return f"{name} turned {state} (GPIO {spec.pin} = {level})"


async def set_relay_timed(
    client,
    registry: RelayRegistry,
    name: str,
    on: bool,
    duration_sec: float,
    final_on: bool,
) -> str:
    """Set a named relay for a duration, then to an explicit final state."""
    spec = registry.get(name)
    if spec is None:
        return registry.unknown_message(name)

    duration = validate_duration(duration_sec)
    if duration is None:
        return "duration_sec must be a finite positive number"

    value = spec.level_for(bool(on))
    final_value = spec.level_for(bool(final_on))
    result = await client.gpio.set_timed(
        pin=spec.pin,
        value=value,
        duration_sec=duration,
        final_value=final_value,
    )
    if not result.ok:
        return (
            f"{name} timed set failed: GPIO {spec.pin}: "
            f"{result.error or 'unknown error'}"
        )

    state = "on" if on else "off"
    final_state = "on" if final_on else "off"
    return (
        f"{name} turned {state} for {duration:g}s; "
        f"the device will turn it {final_state} afterward (GPIO {spec.pin})."
    )


async def all_relays_off(client, registry: RelayRegistry) -> str:
    """Turn every configured relay off.

    Transport exceptions propagate (fail fast); per-relay device errors are
    collected and reported without stopping the remaining relays.
    """
    if not registry:
        return "No relays are configured."

    done: list[str] = []
    failed: list[str] = []

    for spec in registry.sorted_specs():
        level = spec.level_for(False)
        result = await client.gpio.set(spec.pin, level)
        if result.ok:
            done.append(f"{spec.name} (GPIO {spec.pin} = {level})")
        else:
            failed.append(
                f"- {spec.name}: GPIO {spec.pin} write failed: "
                f"{result.error or 'unknown error'}"
            )

    if not failed:
        return "All relays turned off: " + ", ".join(done) + "."

    parts: list[str] = []
    if done:
        parts.append(
            f"Turned off {len(done)} of {len(registry)} relays: "
            + ", ".join(done)
            + "."
        )
    else:
        parts.append("No relays could be turned off.")
    parts.append("Failed:\n" + "\n".join(failed))
    return "\n".join(parts)
