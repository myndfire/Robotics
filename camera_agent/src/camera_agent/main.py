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

from camera_agent.agent_factory import create_agent
from camera_agent.ble import BleSession
from camera_agent.http import HttpDevice
from agent_harness.memory import MessageHistory


_DEFAULT_BASE_URL = "http://localhost:11434/v1"


def _print_response(text: str) -> None:
    """Print agent response in bright cyan to distinguish it from logs."""
    print(f"\033[96m{text}\033[0m")


def _print_error(exc: Exception) -> None:
    """Print an actionable message when the model server is unreachable."""
    detail = str(exc)
    lowered = detail.lower()
    if (
        "connection error" in lowered
        or "connection refused" in lowered
        or "connecterror" in lowered
    ):
        base_url = os.getenv("CAMERA_AGENT_BASE_URL", _DEFAULT_BASE_URL)
        print(
            f"Error: could not reach the model server at {base_url}.\n"
            f"  Is Ollama running? Start it with `ollama serve`, then check:\n"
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
    agent = create_agent(transport)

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
                )
                _print_response(result.output)
            except Exception as e:
                _print_error(e)
    finally:
        try:
            await session.close()
        except Exception as exc:
            print(f"Warning: could not close the {transport} session: {exc}")


if __name__ == "__main__":
    asyncio.run(main())
