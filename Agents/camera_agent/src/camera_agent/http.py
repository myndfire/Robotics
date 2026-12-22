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

import httpx

from embedded_system_services.api_http import ApiHttpClient, ApiHttpError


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
        owns_client = client is None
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
        self._owns_client = owns_client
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


def format_camera_error(device: HttpDevice, exc: Exception) -> str:
    """Turn a camera HTTP failure into an operator-readable message."""
    client = device.client
    base_url = (
        f"http://{client.host}"
        if client.port == 80
        else f"http://{client.host}:{client.port}"
    )
    name = type(exc).__name__
    detail = str(exc).strip()

    if isinstance(exc, ApiHttpError):
        return f"Camera at {base_url} returned HTTP {exc.status}: {exc.body}"

    if isinstance(exc, httpx.TimeoutException):
        return (
            f"Could not reach the camera at {base_url}: {name} "
            f"(no response within {client.timeout:g}s). Check that the board "
            "is powered and on the same Wi-Fi network, and that "
            "CAMERA_AGENT_HTTP_HOST is still its current address "
            "(DHCP may reassign it)."
        )

    if isinstance(exc, httpx.ConnectError):
        reason = f" ({detail})" if detail else ""
        return (
            f"Could not connect to the camera at {base_url}: {name}{reason}. "
            "Check that the board is powered and on the same Wi-Fi network, "
            "and that CAMERA_AGENT_HTTP_HOST is still its current address."
        )

    if detail:
        return f"Camera request to {base_url} failed: {name}: {detail}"
    return f"Camera request to {base_url} failed: {name} (no message)"
