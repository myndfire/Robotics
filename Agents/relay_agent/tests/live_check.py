#!/usr/bin/env python3
"""Live check against a real ApiHTTP board with relays.

One script, no framework, no fakes. It talks to the board over Wi-Fi through
the same relay tools the agent uses, prints one PASS/FAIL line per check, and
exits non-zero if anything failed.

Run from Agents/relay_agent/:

    RELAY_AGENT_HTTP_HOST=192.168.1.16 uv run python tests/live_check.py

What it touches:
    - one configured relay (the first in RELAY_AGENT_RELAYS, or the name in
      RELAY_AGENT_TEST_RELAY): on, read back, off, timed pulse, read back
    - every configured relay is turned off at the end, even on failure

Set RELAY_AGENT_RELAYS in your environment or .env before running; the relay
wiring must match the pin and polarity you configure.
"""

from __future__ import annotations

import asyncio
import os
import sys
from types import SimpleNamespace

from relay_agent.http import HttpSession
from relay_agent.relays import RelayRegistry
from relay_agent.tools.relays_http import (
    all_relays_off_http,
    list_relays_http,
    set_relay_http,
    set_relay_timed_http,
)

_failures: list[str] = []


def check(name: str, ok: bool, detail: str) -> None:
    """Print one result line and remember a failure."""
    print(f"{'PASS' if ok else 'FAIL'}  {name}: {detail}")
    if not ok:
        _failures.append(name)


async def run(session: HttpSession, registry: RelayRegistry) -> None:
    ctx = SimpleNamespace(deps=session)

    async with session.session() as client:
        info = await client.info()
    check("connection", bool(info.id), f"id={info.id} ip={info.ip}")

    if not registry:
        check(
            "relays configured",
            False,
            "RELAY_AGENT_RELAYS is empty; configure at least one relay",
        )
        return

    name = os.getenv("RELAY_AGENT_TEST_RELAY") or registry.sorted_specs()[0].name
    spec = registry.get(name)
    if spec is None:
        check(
            "test relay",
            False,
            f"RELAY_AGENT_TEST_RELAY='{name}' is not in RELAY_AGENT_RELAYS",
        )
        return
    detail = f"{name} (GPIO {spec.pin})"

    listed = await list_relays_http(ctx)
    check("list relays", f"- {name}:" in listed, listed.replace("\n", " | "))

    on = await set_relay_http(ctx, name, True)
    check("relay on", f"{name} turned on" in on, on)

    listed_on = await list_relays_http(ctx)
    check("list on", f"- {name}: on" in listed_on, listed_on.replace("\n", " | "))

    off = await set_relay_http(ctx, name, False)
    check("relay off", f"{name} turned off" in off, off)

    listed_off = await list_relays_http(ctx)
    check("list off", f"- {name}: off" in listed_off, listed_off.replace("\n", " | "))

    timed = await set_relay_timed_http(ctx, name, True, 0.3, False)
    check(
        "timed set",
        "for 0.3s" in timed and "off afterward" in timed,
        timed,
    )
    await asyncio.sleep(0.8)

    listed_after = await list_relays_http(ctx)
    check(
        "timed final state",
        f"- {name}: off" in listed_after,
        listed_after.replace("\n", " | "),
    )

    all_off = await all_relays_off_http(ctx)
    check("all relays off", "turned off" in all_off.lower(), all_off.replace("\n", " | "))

    unknown = await set_relay_http(ctx, "__no_such_relay__", True)
    check("unknown relay", "Unknown relay" in unknown, unknown)

    print(f"Test relay: {detail}")


async def main() -> int:
    host = os.getenv("RELAY_AGENT_HTTP_HOST")
    if not host:
        print(
            "RELAY_AGENT_HTTP_HOST is not set.\n"
            "Point it at the board, for example:\n"
            "  RELAY_AGENT_HTTP_HOST=192.168.1.16 uv run python tests/live_check.py",
            file=sys.stderr,
        )
        return 1

    print(f"Live check against http://{host}/")
    session = HttpSession()
    registry = RelayRegistry.from_env()
    ctx = SimpleNamespace(deps=session)
    try:
        await run(session, registry)
    except Exception as exc:                      # a dropped link is a failure
        check("connection", False, f"{type(exc).__name__}: {exc}")
    finally:
        # Leave every relay safe even when a check above failed.
        try:
            await all_relays_off_http(ctx)
        except Exception:
            pass
        await session.close()

    print()
    if _failures:
        print(f"{len(_failures)} failed: {', '.join(_failures)}")
        return 1
    print("All checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
