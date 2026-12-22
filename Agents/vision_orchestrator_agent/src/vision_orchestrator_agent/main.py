#!/usr/bin/env python3
"""CLI for the vision orchestrator agent.

Usage:
    uv run python -m vision_orchestrator_agent.main

The orchestrator delegates every hardware task: camera work to the camera
specialist and relay work to the relay specialist. Each specialist resolves
its own board settings and may share one board through the process-wide
``BoardHub``.
"""

import asyncio
import os

from dotenv import load_dotenv

load_dotenv()  # read .env into os.environ before any module imports env vars

from agent_harness.memory import InMemoryProvider, MessageHistory
from agent_observability import AgentTracing
from camera_agent.specialist import CameraSpecialist
from embedded_system_services import BoardHub
from relay_agent.specialist import RelaySpecialist

from vision_orchestrator_agent.agent_factory import create_agent
from vision_orchestrator_agent.config import (
    resolve_conversation_id,
    resolve_memory_enabled,
)
from vision_orchestrator_agent.deps import OrchestratorDeps


_DEFAULT_BASE_URL = "http://localhost:11434/v1"


def _print_response(text: str) -> None:
    """Print the agent response in bright cyan to distinguish it from logs."""
    print(f"\033[96m{text}\033[0m")


def _print_error(exc: Exception) -> None:
    """Print an actionable message when the model server is unreachable."""
    detail = str(exc).strip()
    lowered = detail.lower()
    if any(
        marker in lowered
        for marker in (
            "connection error",
            "connection refused",
            "connecterror",
            "connecttimeout",
            "timeouterror",
            "timed out",
            "timeout",
        )
    ):
        base_url = os.getenv("VISION_ORCHESTRATOR_BASE_URL", _DEFAULT_BASE_URL)
        print(
            f"Error: could not reach the model server at {base_url}.\n"
            "  Confirm the server is running, then check:\n"
            f"  curl {base_url}/models"
        )
        return
    print(f"Error: {detail or type(exc).__name__}")


async def main():
    hub = BoardHub()
    camera = CameraSpecialist.from_env(hub)
    relay = RelaySpecialist.from_env(hub)
    deps = OrchestratorDeps(
        camera=camera,
        relay=relay,
        conversation_id=resolve_conversation_id(),
    )
    tracing = AgentTracing.from_env(
        "VISION_ORCHESTRATOR", default_service_name="vision-orchestrator-agent"
    )
    memory = InMemoryProvider() if resolve_memory_enabled() else None
    agent = create_agent(
        observability=tracing.observability if tracing is not None else None,
    )
    if memory is not None:
        agent = agent.with_short_term_memory(memory)

    print("Vision Orchestrator Agent")
    print(f"  Camera: {camera.describe()}")
    print(f"  Relay:  {relay.describe()}")
    print(f"  Board:  {'shared' if camera.board_key == relay.board_key else 'separate'}")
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
                    f"orchestrator-{deps.conversation_id}",
                    deps=deps,
                    save_to=[memory] if memory is not None else None,
                )
                _print_response(result.output)
            except Exception as exc:
                _print_error(exc)
    finally:
        closers = [
            ("camera session", camera.close),
            ("relay session", relay.close),
        ]
        if tracing is not None:
            closers.append(("orchestrator tracing", tracing.shutdown))
        closers.append(("board hub", hub.close))
        for label, closer in closers:
            try:
                await closer()
            except Exception as exc:
                print(f"Warning: could not close {label}: {exc}")


if __name__ == "__main__":
    asyncio.run(main())
