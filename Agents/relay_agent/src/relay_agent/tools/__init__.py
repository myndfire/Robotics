"""Tools exposed to the relay managed agent.

Relay-focused tools only; each submodule owns one concern:

    relays_http → HTTP relay tool adapters over Wi-Fi (``*_http``)
    relays_ble  → BLE relay tool adapters over Bluetooth (unsuffixed)
    display_http → OLED line text over Wi-Fi (``*_http``)
    _debug      → shared logging decorator (``log_tool_call``)

Relay logic lives in ``relay_agent.operations`` and ``relay_agent.relays``.
Import from the package level for convenience.
"""

from relay_agent.tools._debug import log_tool_call
from relay_agent.tools.display_http import (
    clear_display_line_http,
    set_display_line_http,
)
from relay_agent.tools.relays_ble import (
    all_relays_off,
    list_relays,
    set_relay,
    set_relay_timed,
)
from relay_agent.tools.relays_http import (
    all_relays_off_http,
    list_relays_http,
    set_relay_http,
    set_relay_timed_http,
)

__all__ = [
    "list_relays",
    "set_relay",
    "set_relay_timed",
    "all_relays_off",
    "list_relays_http",
    "set_relay_http",
    "set_relay_timed_http",
    "all_relays_off_http",
    "set_display_line_http",
    "clear_display_line_http",
    "log_tool_call",
]
