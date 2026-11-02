"""Persistent BLE session for camera and GPIO tools.

A single :class:`embedded_system_services.api_ble.ApiBleClient` is reused for
the whole agent process. The first hardware tool call connects lazily; later
calls reuse the connection. If a BLE operation fails, the connection is
dropped so the next call reconnects cleanly.

BLE operations are serialized with an ``asyncio.Lock`` because Pydantic AI can
schedule tool calls concurrently and the camera/GPIO notification state is
shared across the connection.
"""

from __future__ import annotations

import asyncio
import os
from contextlib import asynccontextmanager

from embedded_system_services.api_ble import ApiBleClient


class BleSession:
    """One shared BLE connection with reconnect and serialization."""

    def __init__(
        self,
        client: ApiBleClient | None = None,
        device_name: str | None = None,
    ):
        self._client = (
            client
            if client is not None
            else ApiBleClient(
                device_name=device_name
                or os.getenv("CAMERA_AGENT_DEVICE", "ApiBLE")
            )
        )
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
