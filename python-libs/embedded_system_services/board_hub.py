"""Shared access to physical boards for specialists in one process.

``BoardHub`` coordinates the two resources that cannot be owned independently
by agents that may talk to the same physical board:

- one :class:`asyncio.Lock` per board key, so whole specialist turns are
  serialized on a shared HTTP board or BLE device;
- one :class:`SharedBleSession` per BLE device name, so two specialists never
  open competing BLE connections to the same peripheral.

It does not read environment variables, build agents, or call tools. The
composition root creates one hub per process and injects it into the
specialists.
"""

from __future__ import annotations

import asyncio
from contextlib import asynccontextmanager
from dataclasses import dataclass

from embedded_system_services.api_ble import ApiBleClient

TRANSPORTS = ("http", "ble")


@dataclass(frozen=True)
class BoardEndpoint:
    """Where one specialist's board lives.

    ``key`` is the physical board identity used for lock and session sharing:
    ``("http", host, port)`` or ``("ble", device_name)``.
    """

    transport: str
    host: str = ""
    port: int = 80
    timeout: float = 5.0
    expected_id: str | None = None
    device_name: str = "ApiBLE"

    @property
    def key(self) -> tuple:
        """Identity of the physical board behind this endpoint."""
        if self.transport == "http":
            return ("http", self.host, self.port)
        return ("ble", self.device_name)

    def describe(self) -> str:
        """Short human-readable description for startup output."""
        if self.transport == "http":
            base = (
                f"http://{self.host}"
                if self.port == 80
                else f"http://{self.host}:{self.port}"
            )
            return f"HTTP at {base}"
        return f"BLE device {self.device_name!r}"


class SharedBleSession:
    """One shared BLE connection with lazy connect, reconnect, and serialization."""

    def __init__(self, device_name: str):
        self._device_name = device_name
        self._client = ApiBleClient(device_name=device_name)
        self._lock = asyncio.Lock()

    @property
    def device_name(self) -> str:
        """Name of the BLE device this session connects to."""
        return self._device_name

    @property
    def is_connected(self) -> bool:
        """Whether the underlying BLE client is currently connected."""
        return self._client.is_connected

    async def _ensure_connected(self) -> None:
        if not self._client.is_connected:
            await self._client.connect()

    @asynccontextmanager
    async def session(self):
        """Lock the session, ensure connection, and yield the BLE client."""
        async with self._lock:
            await self._ensure_connected()
            try:
                yield self._client
            except Exception:
                try:
                    await self._client.disconnect()
                except Exception:
                    pass
                raise

    async def close(self) -> None:
        """Disconnect the shared session."""
        async with self._lock:
            await self._client.disconnect()


class BoardHub:
    """One process's shared locks and BLE sessions, keyed by physical board."""

    def __init__(self) -> None:
        self._locks: dict[tuple, asyncio.Lock] = {}
        self._ble_sessions: dict[str, SharedBleSession] = {}

    def lock_for(self, board_key: tuple) -> asyncio.Lock:
        """Return the lock for ``board_key``, creating it on first use."""
        return self._locks.setdefault(board_key, asyncio.Lock())

    def ble_session(self, device_name: str) -> SharedBleSession:
        """Return the shared BLE session for ``device_name``."""
        session = self._ble_sessions.get(device_name)
        if session is None:
            session = SharedBleSession(device_name)
            self._ble_sessions[device_name] = session
        return session

    async def close(self) -> None:
        """Close every shared BLE session once."""
        sessions = list(self._ble_sessions.values())
        self._ble_sessions.clear()
        for session in sessions:
            await session.close()

    async def __aenter__(self) -> "BoardHub":
        return self

    async def __aexit__(self, *_exc: object) -> None:
        await self.close()
