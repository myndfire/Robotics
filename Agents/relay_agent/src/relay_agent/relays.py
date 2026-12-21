"""Relay domain model.

A relay is a GPIO output with a logical name. ``RelaySpec`` owns one relay's
definition and polarity mapping; ``RelayRegistry`` owns the validated set of
configured relays. Neither touches hardware or formats live pin state.

Relays come from ``RELAY_AGENT_RELAYS`` as a JSON object:

    {"pump":{"pin":14,"active_high":true,"description":"Water pump"}}

Each relay needs a ``pin`` (0-255); ``active_high`` defaults to true and
``description`` is optional. Misconfiguration fails at startup instead of
driving the wrong pin.
"""

from __future__ import annotations

import json
import os
from dataclasses import dataclass
from typing import Iterable

# Unsafe pins on a bare ESP32-S3: BOOT, flash/strap, USB D-/D+ and strapping
# pins. The firmware still enforces its own reserved pins and answers
# ``pin_reserved``; this list only catches obvious mistakes at startup.
_DEFAULT_RESERVED_PINS = frozenset({0, 3, 19, 20, 45, 46})


def _reserved_pins_from_env() -> frozenset[int]:
    """Reserved pins from RELAY_AGENT_RESERVED_PINS, or the safe default."""
    raw = os.getenv("RELAY_AGENT_RESERVED_PINS", "").strip()
    if not raw:
        return _DEFAULT_RESERVED_PINS

    pins: set[int] = set()
    for part in raw.split(","):
        item = part.strip()
        if not item:
            continue
        try:
            pin = int(item)
        except ValueError as exc:
            raise ValueError(
                f"RELAY_AGENT_RESERVED_PINS entries must be integers; got {item!r}"
            ) from exc
        if not 0 <= pin <= 255:
            raise ValueError(
                f"RELAY_AGENT_RESERVED_PINS entry {pin} is outside 0-255"
            )
        pins.add(pin)
    return frozenset(pins)


@dataclass(frozen=True)
class RelaySpec:
    """One configured relay: name, pin, polarity and description."""

    name: str
    pin: int
    active_high: bool = True
    description: str = ""

    @property
    def polarity(self) -> str:
        return "active-high" if self.active_high else "active-low"

    def level_for(self, on: bool) -> int:
        """Map a logical on/off state to an electrical level."""
        return 1 if bool(on) == self.active_high else 0

    def is_on(self, level: int) -> bool:
        """Map an electrical level back to a logical on/off state."""
        return bool(level) == self.active_high


class RelayRegistry:
    """The validated set of configured relays."""

    def __init__(self, specs: Iterable[RelaySpec] = ()):
        self._specs: dict[str, RelaySpec] = {spec.name: spec for spec in specs}

    @classmethod
    def from_env(cls) -> "RelayRegistry":
        raw = os.getenv("RELAY_AGENT_RELAYS", "").strip()
        if not raw:
            return cls()
        try:
            data = json.loads(raw)
        except json.JSONDecodeError as exc:
            raise ValueError(f"RELAY_AGENT_RELAYS is not valid JSON: {exc}") from exc
        return cls.from_mapping(data, reserved=_reserved_pins_from_env())

    @classmethod
    def from_mapping(
        cls,
        data: object,
        reserved: frozenset[int] | None = None,
    ) -> "RelayRegistry":
        if not isinstance(data, dict):
            raise ValueError("RELAY_AGENT_RELAYS must be a JSON object")

        reserved_pins = _DEFAULT_RESERVED_PINS if reserved is None else reserved
        specs: list[RelaySpec] = []
        pins_seen: dict[int, str] = {}
        for name, spec in data.items():
            if not isinstance(name, str) or not name.strip():
                raise ValueError("Relay names must be non-empty strings")
            if not isinstance(spec, dict):
                raise ValueError(f"Relay '{name}' must be a JSON object")

            pin = spec.get("pin")
            if isinstance(pin, bool) or not isinstance(pin, int) or not 0 <= pin <= 255:
                raise ValueError(
                    f"Relay '{name}' requires an integer 'pin' between 0 and 255"
                )
            if pin in reserved_pins:
                raise ValueError(
                    f"Relay '{name}' uses reserved pin {pin} "
                    "(BOOT, flash LED, USB, strapping, or RELAY_AGENT_RESERVED_PINS)"
                )
            if pin in pins_seen:
                raise ValueError(
                    f"Relay '{name}' reuses GPIO {pin} already assigned to "
                    f"'{pins_seen[pin]}'"
                )

            active_high = spec.get("active_high", True)
            if not isinstance(active_high, bool):
                raise ValueError(
                    f"Relay '{name}' active_high must be true or false"
                )

            specs.append(
                RelaySpec(
                    name=name,
                    pin=pin,
                    active_high=active_high,
                    description=str(spec.get("description", "")).strip(),
                )
            )
            pins_seen[pin] = name

        return cls(specs)

    def __bool__(self) -> bool:
        return bool(self._specs)

    def __len__(self) -> int:
        return len(self._specs)

    def get(self, name: str) -> RelaySpec | None:
        return self._specs.get(name)

    def sorted_specs(self) -> list[RelaySpec]:
        return sorted(self._specs.values(), key=lambda spec: spec.name)

    def describe(self) -> str:
        """Build the system-prompt section describing known relays."""
        if not self._specs:
            return (
                "Known relays: none configured. Tell the user to set "
                "RELAY_AGENT_RELAYS, for example "
                '{"pump":{"pin":14,"active_high":true,"description":"Water pump"}}.'
            )

        lines = ["Known relays:"]
        for spec in self.sorted_specs():
            detail = f" — {spec.description}" if spec.description else ""
            lines.append(
                f"- {spec.name}: GPIO {spec.pin}, {spec.polarity}{detail}"
            )
        return "\n".join(lines)

    def unknown_message(self, name: str) -> str:
        """Explain an unknown relay name and list the configured ones."""
        known = ", ".join(spec.name for spec in self.sorted_specs()) or "none configured"
        return f"Unknown relay '{name}'. Known relays: {known}."
