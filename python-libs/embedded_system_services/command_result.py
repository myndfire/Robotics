"""Shared result type for hardware commands.

Both transports answer the same command vocabulary:

- BLE: ``ApiBleClient.execute("gpio.set", ...)`` over the AC01 characteristic.
- HTTP: ``ApiHttpClient.gpio.set(...)`` over ``POST /gpio/command``.

They differ in transport, not in meaning, so they share one result object.
Keeping it here also stops one client from importing the other.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import Any


@dataclass
class CommandResult:
    """Result of one hardware command.

    Attributes:
        ok: True when the device applied the command.
        error: Device error word when ok is False, e.g. "invalid_pin",
            "pin_reserved" or "timeout".
        value: Read value, when the command returns one (gpio.get).
        raw: The complete reply, for pin lists or fields this class omits.
    """

    ok: bool
    error: str = ""
    value: int | None = None
    raw: dict[str, Any] = field(default_factory=dict)
