"""Shared state passed to the orchestrator's tools."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Protocol


class Specialist(Protocol):
    """Handle the orchestrator uses to ask a specialist to do something."""

    async def ask(self, task: str, conversation_id: str = "default") -> str:
        ...


@dataclass
class OrchestratorDeps:
    """The two specialist handles available to the orchestrator's tools.

    The orchestrator never reads or carries board definitions, sessions,
    locks, or specialist prompts and histories.
    """

    camera: Specialist
    relay: Specialist
    conversation_id: str
