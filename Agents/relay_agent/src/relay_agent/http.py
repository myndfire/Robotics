"""Serialized HTTP access to one ApiHTTP board.

``HttpSession`` owns the client lifecycle, one asyncio lock and the
``session()`` context manager. Settings parsing lives in ``config.py`` and
error wording in ``format_device_error``; neither is mixed into the session.
"""

from __future__ import annotations

import asyncio
from contextlib import asynccontextmanager

import httpx

from embedded_system_services.api_http import ApiHttpClient, ApiHttpError

from relay_agent.config import HttpSettings


class HttpSession:
    """One ApiHTTP board's client with serialized access."""

    def __init__(
        self,
        settings: HttpSettings | None = None,
        client: ApiHttpClient | None = None,
    ):
        self._owns_client = client is None
        if client is None:
            resolved = settings or HttpSettings.from_env()
            client = ApiHttpClient(
                resolved.host,
                port=resolved.port,
                expected_id=resolved.expected_id,
                timeout=resolved.timeout,
            )
        self._client = client
        self._lock = asyncio.Lock()

    @property
    def client(self) -> ApiHttpClient:
        """The underlying client, for tools that need a specific endpoint."""
        return self._client

    @asynccontextmanager
    async def session(self):
        """Serialize access and yield the client.

        The firmware serves one request at a time, so a multi-relay action
        must not overlap another request.
        """
        async with self._lock:
            yield self._client

    async def close(self) -> None:
        """Close the underlying connections."""
        if self._owns_client:
            await self._client.aclose()


def format_device_error(session: HttpSession, exc: Exception) -> str:
    """Turn a board HTTP failure into an operator-readable message."""
    client = session.client
    base_url = (
        f"http://{client.host}"
        if client.port == 80
        else f"http://{client.host}:{client.port}"
    )
    name = type(exc).__name__
    detail = str(exc).strip()

    if isinstance(exc, ApiHttpError):
        return f"Board at {base_url} returned HTTP {exc.status}: {exc.body}"

    if isinstance(exc, httpx.TimeoutException):
        return (
            f"Could not reach the board at {base_url}: {name} "
            f"(no response within {client.timeout:g}s). Check that the board "
            "is powered and on the same Wi-Fi network, and that "
            "RELAY_AGENT_HTTP_HOST is still its current address "
            "(DHCP may reassign it)."
        )

    if isinstance(exc, httpx.ConnectError):
        reason = f" ({detail})" if detail else ""
        return (
            f"Could not connect to the board at {base_url}: {name}{reason}. "
            "Check that the board is powered and on the same Wi-Fi network, "
            "and that RELAY_AGENT_HTTP_HOST is still its current address."
        )

    if detail:
        return f"Board request to {base_url} failed: {name}: {detail}"
    return f"Board request to {base_url} failed: {name} (no message)"
