"""Serialized, lazily connected access to one ApiBLE device.

``BleSession`` owns the client lifecycle, lazy connect/reconnect, one asyncio
lock and the ``session()`` context manager. Settings parsing lives in
``config.py``.
"""

from __future__ import annotations

import asyncio
from contextlib import asynccontextmanager

from embedded_system_services.api_ble import ApiBleClient

from relay_agent.config import BleSettings


class BleSession:
    """One ApiBLE device's client with lazy connect and serialization."""

    def __init__(
        self,
        settings: BleSettings | None = None,
        client: ApiBleClient | None = None,
    ):
        if client is None:
            resolved = settings or BleSettings.from_env()
            client = ApiBleClient(device_name=resolved.device_name)
        self._client = client
        self._lock = asyncio.Lock()

    @property
    def is_connected(self) -> bool:
        """Whether the underlying BLE client is currently connected."""
        return self._client.is_connected

    async def _ensure_connected(self) -> None:
        """Connect if the session is not already connected."""
        if not self._client.is_connected:
            await self._client.connect()

    @asynccontextmanager
    async def session(self):
        """Lock the session, ensure it is connected, and yield the client.

        The connection is intentionally not closed on exit. If the operation
        raises, the connection is dropped so the next call reconnects.
        """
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
