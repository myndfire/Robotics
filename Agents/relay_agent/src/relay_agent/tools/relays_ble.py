"""BLE relay tools (ApiBLE firmware).

The same relay-focused tool set as ``relays_http.py``, over the Bluetooth
HardwareControl service. Thin transport adapters: open a ``BleSession`` and
call the shared operation in ``operations.py``. Names are unsuffixed so a
future MCP server can register both sets without collisions.
"""

from __future__ import annotations

from pydantic_ai import RunContext

from relay_agent import operations
from relay_agent.ble import BleSession
from relay_agent.relays import RelayRegistry
from relay_agent.tools._debug import log_tool_call


@log_tool_call
async def list_relays(ctx: RunContext[BleSession]) -> str:
    """List configured relays and their live on/off state over Bluetooth.

    Relays come from RELAY_AGENT_RELAYS. Use this to check whether a relay is
    currently on or off, or to show the user which relays exist.

    Returns:
        str: One line per relay with its state, pin and polarity, or an error.
    """
    registry = RelayRegistry.from_env()
    async with ctx.deps.session() as client:
        return await operations.list_relays(client, registry)


@log_tool_call
async def set_relay(
    ctx: RunContext[BleSession],
    name: str,
    on: bool,
) -> str:
    """Turn a named relay on or off over Bluetooth.

    Relays come from RELAY_AGENT_RELAYS. For an unknown name, list the
    configured relays or ask the user rather than guessing a pin.

    Args:
        name: Relay name from the map, e.g. "pump".
        on: True to turn the relay on, False to turn it off.

    Returns:
        str: Confirmation or an explanation of the unknown relay.
    """
    registry = RelayRegistry.from_env()
    async with ctx.deps.session() as client:
        return await operations.set_relay(client, registry, name, on)


@log_tool_call
async def set_relay_timed(
    ctx: RunContext[BleSession],
    name: str,
    on: bool,
    duration_sec: float,
    final_on: bool,
) -> str:
    """Set a named relay for a duration, then to an explicit final state.

    Use one call for the whole action, e.g. "turn the pump on for 5 seconds
    then off" -> name="pump", on=True, duration_sec=5, final_on=False. The
    ESP32 owns the timer, so this returns immediately. The final state is
    required; if the user does not state it, ask before calling.

    Args:
        name: Relay name from RELAY_AGENT_RELAYS.
        on: Temporary logical state, True for on.
        duration_sec: Seconds to hold the temporary state; must be positive.
        final_on: Logical state after the duration.

    Returns:
        str: Confirmation or an explanation of the unknown relay.
    """
    registry = RelayRegistry.from_env()
    async with ctx.deps.session() as client:
        return await operations.set_relay_timed(
            client, registry, name, on, duration_sec, final_on
        )


@log_tool_call
async def all_relays_off(ctx: RunContext[BleSession]) -> str:
    """Turn every configured relay off over Bluetooth.

    Use this for "turn everything off", "shut all relays", or an emergency
    stop. The whole series holds the session lock so no other command
    interleaves.

    Returns:
        str: Per-relay results, or an explanation when no relays are configured.
    """
    registry = RelayRegistry.from_env()
    async with ctx.deps.session() as client:
        return await operations.all_relays_off(client, registry)
