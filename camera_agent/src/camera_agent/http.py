"""Persistent HTTP connection for the ApiHTTP camera and GPIO tools.

Mirrors :class:`camera_agent.ble.BleSession`: one client for the whole agent
process, created lazily from environment variables, one asyncio lock so tool
calls never overlap on a firmware that serves one request at a time, and a
``session()`` context manager the tools use.

Nothing here knows about cameras or GPIO; the tools do.
"""

from __future__ import annotations

import asyncio
import os
from contextlib import asynccontextmanager

from embedded_system_services.api_http import ApiHttpClient


class HttpDevice:
    """One ApiHTTP camera, reached over Wi-Fi."""

    def __init__(
        self,
        client: ApiHttpClient | None = None,
        host: str | None = None,
        port: int | None = None,
        expected_id: str | None = None,
        timeout: float | None = None,
    ):
        if client is None:
            resolved_host = host or os.getenv("CAMERA_AGENT_HTTP_HOST", "")
            if not resolved_host:
                raise ValueError(
                    "CAMERA_AGENT_HTTP_HOST is not set. Point it at the camera, "
                    "for example CAMERA_AGENT_HTTP_HOST=192.168.1.16"
                )
            client = ApiHttpClient(
                resolved_host,
                port=int(port or os.getenv("CAMERA_AGENT_HTTP_PORT", "80")),
                expected_id=expected_id or os.getenv("CAMERA_AGENT_CAMERA_ID") or None,
                timeout=float(
                    timeout or os.getenv("CAMERA_AGENT_HTTP_TIMEOUT", "5")
                ),
            )
        self._client = client
        self._owns_client = client is not None
        self._lock = asyncio.Lock()

    @property
    def client(self) -> ApiHttpClient:
        """The underlying client, for tools that need a specific endpoint."""
        return self._client

    @asynccontextmanager
    async def session(self):
        """Serialize access and yield the client.

        The HTTP client keeps its connections; there is no connect step. The
        lock matters because the firmware serves one request at a time, so a
        capture and a GPIO write must not be in flight together.
        """
        async with self._lock:
            yield self._client

    async def close(self) -> None:
        """Close the underlying connections."""
        if self._owns_client:
            await self._client.aclose()
