#!/usr/bin/env python3
"""CLI for the camera agent — natural language camera and GPIO control.

Usage:
    uv run python -m camera_agent.main

Prerequisites:
    - CAMERA_AGENT_TRANSPORT=http (default): an ESP32-S3 running ApiHTTP
      firmware, reachable at CAMERA_AGENT_HTTP_HOST on the same Wi-Fi.
    - CAMERA_AGENT_TRANSPORT=ble: ApiBLE firmware and Bluetooth on this computer.
    - LLM configured via CAMERA_AGENT_PROVIDER / CAMERA_AGENT_MODEL (or .env).
"""

import asyncio
import os

from dotenv import load_dotenv

load_dotenv()  # read .env into os.environ before any module imports env vars

from agent_observability import AgentTracing

from camera_agent.agent_factory import create_agent, resolve_memory_enabled
from camera_agent.ble import BleSession
from camera_agent.http import HttpDevice
from agent_harness.memory import InMemoryProvider, MessageHistory


_DEFAULT_BASE_URL = "http://localhost:11434/v1"


def _print_response(text: str) -> None:
    """Print agent response in bright cyan to distinguish it from logs."""
    print(f"\033[96m{text}\033[0m")


def _print_error(exc: Exception, transport: str = "http") -> None:
    """Print an actionable message when a server or the camera is unreachable."""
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
        host = os.getenv("CAMERA_AGENT_HTTP_HOST", "<unset>")
        port = os.getenv("CAMERA_AGENT_HTTP_PORT", "80")
        print(
            f"Error: could not reach the camera at http://{host}:{port}.\n"
            "  Check that the board is powered and on the same Wi-Fi network,\n"
            "  and that CAMERA_AGENT_HTTP_HOST is still its current address\n"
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
        base_url = os.getenv("CAMERA_AGENT_BASE_URL", _DEFAULT_BASE_URL)
        print(
            f"Error: could not reach the model server at {base_url}.\n"
            f"  Confirm the server is running, then check:\n"
            f"  curl {base_url}/models"
        )
        return
    print(f"Error: {exc}")


async def main():
    transport = os.getenv("CAMERA_AGENT_TRANSPORT", "http").strip().lower()
    if transport == "http":
        session = HttpDevice()
        where = os.getenv("CAMERA_AGENT_HTTP_HOST", "<unset>")
        print("Camera Agent")
        print(f"  Transport: HTTP (ApiHTTP at {where})")
        print("  Wi-Fi is checked on the first camera or GPIO command.")
    else:
        session = BleSession()
        print("Camera Agent")
        print("  Transport: BLE (ApiBLE)")
        print("  Bluetooth connects lazily on the first hardware command.")
    tracing = AgentTracing.from_env(
        "CAMERA_AGENT", default_service_name="camera-agent"
    )
    memory = InMemoryProvider() if resolve_memory_enabled() else None
    agent = create_agent(
        transport,
        observability=tracing.observability if tracing is not None else None,
    )
    if memory is not None:
        agent = agent.with_short_term_memory(memory)

    print("  Type 'exit' or 'quit' to stop.")
    print()

    try:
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
                    "camera-session",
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
