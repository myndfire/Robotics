#!/usr/bin/env python3
"""CLI for the camera agent — natural language camera control via BLE.

Usage:
    uv run python -m camera_agent.main

Prerequisites:
    - ESP32-S3 running ApiBLE firmware (flashed from Robotics/firmware/apps/ApiBLE)
    - Bluetooth enabled on this computer
    - LLM configured via CAMERA_AGENT_PROVIDER / CAMERA_AGENT_MODEL env vars (or .env)
"""

import asyncio
import os

from dotenv import load_dotenv

load_dotenv()  # read .env into os.environ before any module imports env vars

from camera_agent.agent_factory import create_agent
from camera_agent.ble import BleSession
from agent_harness.memory import MessageHistory


_DEFAULT_BASE_URL = "http://localhost:8000/v1"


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
            f"  Is vLLM running? Check with: curl {base_url}/models"
        )
        return
    print(f"Error: {exc}")


async def main():
    session = BleSession()
    agent = create_agent()

    print("Camera Agent")
    print("  Type 'exit' or 'quit' to stop.")
    print("  Ensure ApiBLE firmware is running on ESP32-S3.")
    print("  BLE connects lazily on the first hardware command.")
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
            print(f"Warning: could not close BLE session: {exc}")


if __name__ == "__main__":
    asyncio.run(main())
