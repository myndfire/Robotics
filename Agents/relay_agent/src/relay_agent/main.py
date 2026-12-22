#!/usr/bin/env python3
"""CLI for the relay agent — natural language relay control.

Usage:
    uv run python -m relay_agent.main

Prerequisites:
    - RELAY_AGENT_TRANSPORT=http (default): an ESP32-S3 running ApiHTTP
      firmware, reachable at RELAY_AGENT_HTTP_HOST on the same Wi-Fi.
    - RELAY_AGENT_TRANSPORT=ble: ApiBLE firmware and Bluetooth on this computer.
    - LLM configured via RELAY_AGENT_PROVIDER / RELAY_AGENT_MODEL (or .env).
    - Relays configured via RELAY_AGENT_RELAYS (see .env.example).
"""

import asyncio
import os

from dotenv import load_dotenv

load_dotenv()  # read .env into os.environ before any module imports env vars

from agent_observability import AgentTracing

from relay_agent.agent_factory import create_agent
from relay_agent.ble import BleSession
from relay_agent.config import (
    BleSettings,
    HttpSettings,
    StartupSettings,
    resolve_memory_enabled,
    resolve_transport,
)
from relay_agent.http import HttpSession, format_device_error
from relay_agent.relays import RelayRegistry
from relay_agent.startup import initialize_relays_off
from agent_harness.memory import InMemoryProvider, MessageHistory


_DEFAULT_BASE_URL = "http://localhost:11434/v1"


def _print_response(text: str) -> None:
    """Print agent response in bright cyan to distinguish it from logs."""
    print(f"\033[96m{text}\033[0m")


def _print_error(exc: Exception, transport: str = "http") -> None:
    """Print an actionable message when a server or the board is unreachable."""
    detail = str(exc)
    lowered = detail.lower()
    if transport == "http" and "retries exhausted" in lowered and any(
        phrase in lowered
        for phrase in (
            "all connection attempts failed",
            "connection error",
            "connection refused",
            "connecterror",
            "connecttimeout",
            "timeouterror",
            "timed out",
            "timeout",
        )
    ):
        host = os.getenv("RELAY_AGENT_HTTP_HOST", "<unset>")
        port = os.getenv("RELAY_AGENT_HTTP_PORT", "80")
        print(
            f"Error: could not reach the relay board at http://{host}:{port}.\n"
            "  Check that the board is powered and on the same Wi-Fi network,\n"
            "  and that RELAY_AGENT_HTTP_HOST is still its current address\n"
            "  (DHCP may reassign it).\n"
            f"  Try: curl http://{host}:{port}/info"
        )
        return
    if (
        "connection error" in lowered
        or "connection refused" in lowered
        or "connecterror" in lowered
        or "connecttimeout" in lowered
        or "timeout" in lowered
    ):
        base_url = os.getenv("RELAY_AGENT_BASE_URL", _DEFAULT_BASE_URL)
        print(
            f"Error: could not reach the model server at {base_url}.\n"
            f"  Confirm the server is running, then check:\n"
            f"  curl {base_url}/models"
        )
        return
    print(f"Error: {exc}")


async def _initialize_if_enabled(
    session,
    transport: str,
    registry: RelayRegistry,
    startup: StartupSettings,
) -> None:
    """Run the opt-in startup initialization and report the outcome."""
    if not startup.init_relays_off:
        return
    try:
        note = await initialize_relays_off(session, registry)
        print(f"  Relay init: {note}")
    except Exception as exc:
        detail = (
            format_device_error(session, exc)
            if transport == "http"
            else str(exc)
        )
        print(f"  Warning: could not initialize relays off: {detail}")


async def main():
    transport = resolve_transport()
    registry = RelayRegistry.from_env()

    if transport == "http":
        session = HttpSession(HttpSettings.from_env())
        where = os.getenv("RELAY_AGENT_HTTP_HOST", "<unset>")
        print("Relay Agent")
        print(f"  Transport: HTTP (ApiHTTP at {where})")
        print("  Wi-Fi is checked on the first relay command.")
    else:
        session = BleSession(BleSettings.from_env())
        print("Relay Agent")
        print("  Transport: BLE (ApiBLE)")
        print("  Bluetooth connects lazily on the first hardware command.")

    tracing = AgentTracing.from_env(
        "RELAY_AGENT", default_service_name="relay-agent"
    )
    memory = InMemoryProvider() if resolve_memory_enabled() else None
    agent = create_agent(
        transport,
        registry,
        observability=tracing.observability if tracing is not None else None,
    )
    if memory is not None:
        agent = agent.with_short_term_memory(memory)
    startup = StartupSettings.from_env()

    print("  Type 'exit' or 'quit' to stop.")
    print()

    try:
        await _initialize_if_enabled(session, transport, registry, startup)

        while True:
            try:
                prompt = input("> ")
            except (EOFError, KeyboardInterrupt):
                print()
                break

            if prompt.lower() in ("exit", "quit", ""):
                break

            try:
                result = await agent.run(
                    prompt,
                    MessageHistory(),
                    "relay-session",
                    deps=session,
                    save_to=[memory] if memory is not None else None,
                )
                _print_response(result.output)
            except Exception as e:
                _print_error(e, transport)
    finally:
        try:
            await session.close()
        except Exception as exc:
            print(f"Warning: could not close the {transport} session: {exc}")
        if tracing is not None:
            try:
                await tracing.shutdown()
            except Exception as exc:
                print(f"Warning: could not flush tracing: {exc}")


if __name__ == "__main__":
    asyncio.run(main())
