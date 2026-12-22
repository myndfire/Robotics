"""Relay specialist runtime used by orchestrators.

Owns everything the relay agent needs to run: its ``ManagedAgent``, optional
private short-term memory, board endpoint configuration, and board session.
Callers only use :meth:`RelaySpecialist.ask`; prompts, tools, histories, and
hardware access stay inside this runtime.
"""

from __future__ import annotations

import os

from agent_harness import ManagedAgent
from agent_harness.memory import InMemoryProvider, MessageHistory
from agent_observability import AgentTracing
from embedded_system_services.board_hub import (
    TRANSPORTS,
    BoardEndpoint,
    BoardHub,
    SharedBleSession,
)

from relay_agent.agent_factory import create_agent
from relay_agent.config import HttpSettings, resolve_memory_enabled
from relay_agent.http import HttpSession
from relay_agent.relays import RelayRegistry


def resolve_endpoint() -> BoardEndpoint:
    """Resolve the relay board from RELAY_AGENT_* environment variables."""
    transport = (os.getenv("RELAY_AGENT_TRANSPORT") or "http").strip().lower()
    if transport not in TRANSPORTS:
        raise ValueError(
            f"RELAY_AGENT_TRANSPORT must be one of {', '.join(TRANSPORTS)}; "
            f"got {transport!r}"
        )

    if transport == "ble":
        return BoardEndpoint(
            transport="ble",
            device_name=os.getenv("RELAY_AGENT_DEVICE", "ApiBLE"),
        )

    host = os.getenv("RELAY_AGENT_HTTP_HOST", "").strip()
    if not host:
        raise ValueError(
            "RELAY_AGENT_HTTP_HOST is not set. Point it at the board, "
            "for example RELAY_AGENT_HTTP_HOST=192.168.1.16"
        )
    return BoardEndpoint(
        transport="http",
        host=host,
        port=int(os.getenv("RELAY_AGENT_HTTP_PORT", "80")),
        timeout=float(os.getenv("RELAY_AGENT_HTTP_TIMEOUT", "5")),
        expected_id=os.getenv("RELAY_AGENT_DEVICE_ID") or None,
    )


class RelaySpecialist:
    """Self-contained relay specialist for delegation from an orchestrator."""

    def __init__(
        self,
        agent: ManagedAgent,
        memory: InMemoryProvider | None,
        endpoint: BoardEndpoint,
        session: HttpSession | SharedBleSession,
        hub: BoardHub,
        *,
        owns_session: bool,
        tracing: AgentTracing | None = None,
    ) -> None:
        self._agent = agent
        self._memory = memory
        self._endpoint = endpoint
        self._session = session
        self._hub = hub
        self._owns_session = owns_session
        self._tracing = tracing

    @property
    def endpoint(self) -> BoardEndpoint:
        """Resolved endpoint this specialist talks to."""
        return self._endpoint

    @property
    def board_key(self) -> tuple:
        """Physical board identity used for shared locking."""
        return self._endpoint.key

    def describe(self) -> str:
        """Human-readable endpoint description for startup output."""
        return self._endpoint.describe()

    @classmethod
    def from_env(cls, hub: BoardHub) -> "RelaySpecialist":
        """Build the specialist from RELAY_AGENT_* variables using ``hub``."""
        endpoint = resolve_endpoint()
        if endpoint.transport == "http":
            session: HttpSession | SharedBleSession = HttpSession(
                HttpSettings(
                    host=endpoint.host,
                    port=endpoint.port,
                    timeout=endpoint.timeout,
                    expected_id=endpoint.expected_id,
                )
            )
            owns_session = True
        else:
            session = hub.ble_session(endpoint.device_name)
            owns_session = False

        tracing = AgentTracing.from_env(
            "RELAY_AGENT", default_service_name="relay-agent"
        )
        memory = InMemoryProvider() if resolve_memory_enabled() else None
        agent = create_agent(
            endpoint.transport,
            RelayRegistry.from_env(),
            observability=tracing.observability if tracing is not None else None,
        )
        if memory is not None:
            agent = agent.with_short_term_memory(memory)
        return cls(
            agent=agent,
            memory=memory,
            endpoint=endpoint,
            session=session,
            hub=hub,
            owns_session=owns_session,
            tracing=tracing,
        )

    async def ask(self, task: str, conversation_id: str = "default") -> str:
        """Run one relay task, using private history when memory is enabled."""
        session_id = f"relay-{conversation_id}"
        save_to = [self._memory] if self._memory is not None else None
        async with self._hub.lock_for(self._endpoint.key):
            try:
                result = await self._agent.run(
                    task,
                    MessageHistory(),
                    session_id,
                    deps=self._session,
                    save_to=save_to,
                )
            except Exception as exc:
                detail = str(exc).strip()
                reason = (
                    f"{type(exc).__name__}: {detail}"
                    if detail
                    else type(exc).__name__
                )
                return f"The relay specialist failed: {reason}"

        text = str(result.output or "").strip()
        return text or "The relay specialist returned no answer."

    async def close(self) -> None:
        """Close the session if owned and flush any trace provider."""
        try:
            if self._owns_session:
                await self._session.close()
        finally:
            if self._tracing is not None:
                await self._tracing.shutdown()
