"""HTTP relay tools (ApiHTTP firmware).

Thin transport adapters: open an ``HttpSession``, call the shared operation in
``operations.py`` with the relay registry, and translate HTTP failures into
readable text. Names carry ``_http`` so a future MCP server can register both
this set and the BLE set without collisions.
"""

from __future__ import annotations

from pydantic_ai import RunContext

from relay_agent import operations
from relay_agent.http import HttpSession, format_device_error
from relay_agent.relays import RelayRegistry
from relay_agent.tools._debug import log_tool_call


@log_tool_call
async def list_relays_http(ctx: RunContext[HttpSession]) -> str:
    """List configured relays and their live on/off state over Wi-Fi.

    Relays come from RELAY_AGENT_RELAYS. Use this to check whether a relay is
    currently on or off, or to show the user which relays exist.

    Returns:
        str: One line per relay with its state, pin and polarity, or an error.
    """
    registry = RelayRegistry.from_env()
    try:
        async with ctx.deps.session() as client:
            return await operations.list_relays(client, registry)
    except Exception as exc:
        return format_device_error(ctx.deps, exc)


@log_tool_call
async def set_relay_http(
    ctx: RunContext[HttpSession],
    name: str,
    on: bool,
) -> str:
    """Turn a named relay on or off over Wi-Fi.

    Relays come from RELAY_AGENT_RELAYS. For an unknown name, list the
    configured relays or ask the user rather than guessing a pin.

    Args:
        name: Relay name from the map, e.g. "pump".
        on: True to turn the relay on, False to turn it off.

    Returns:
        str: Confirmation or an explanation of the unknown relay.
    """
    registry = RelayRegistry.from_env()
    try:
        async with ctx.deps.session() as client:
            return await operations.set_relay(client, registry, name, on)
    except Exception as exc:
        return format_device_error(ctx.deps, exc)


@log_tool_call
async def set_relay_timed_http(
    ctx: RunContext[HttpSession],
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
    try:
        async with ctx.deps.session() as client:
            return await operations.set_relay_timed(
                client, registry, name, on, duration_sec, final_on
            )
    except Exception as exc:
        return format_device_error(ctx.deps, exc)


@log_tool_call
async def all_relays_off_http(ctx: RunContext[HttpSession]) -> str:
    """Turn every configured relay off over Wi-Fi.

    Use this for "turn everything off", "shut all relays", or an emergency
    stop. The whole series holds the session lock so no other command
    interleaves.

    Returns:
        str: Per-relay results, or an explanation when no relays are configured.
    """
    registry = RelayRegistry.from_env()
    try:
        async with ctx.deps.session() as client:
            return await operations.all_relays_off(client, registry)
    except Exception as exc:
        return format_device_error(ctx.deps, exc)
