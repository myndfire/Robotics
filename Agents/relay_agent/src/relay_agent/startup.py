"""Opt-in process-startup actions.

Kept separate from the CLI so the startup policy has one responsibility and can
be tested without driving the interactive loop. Transport exceptions propagate
so the caller can report them; no printing happens here.
"""

from __future__ import annotations

from relay_agent.operations import all_relays_off
from relay_agent.relays import RelayRegistry


async def initialize_relays_off(session, registry: RelayRegistry) -> str:
    """Turn every configured relay off through the session's GPIO client.

    Fails fast on transport exceptions (the first connection error aborts the
    series); per-relay device errors are collected by ``all_relays_off``.
    """
    if not registry:
        return "No relays are configured; skipping initialization."
    async with session.session() as client:
        return await all_relays_off(client, registry)
