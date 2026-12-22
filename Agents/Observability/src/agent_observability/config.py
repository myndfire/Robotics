"""Per-agent OpenTelemetry environment configuration.

Each agent has its own prefix (``CAMERA_AGENT``, ``RELAY_AGENT``,
``VISION_ORCHESTRATOR``) so tracing can be enabled, sampled, named, and
exported independently even when several agents share one process.
"""

from __future__ import annotations

import json
import os
from dataclasses import dataclass, field
from urllib.parse import urlparse

DEFAULT_ENDPOINT = "http://localhost:4317"
DEFAULT_SAMPLE_RATE = 1.0
_TRUTHY = ("1", "true", "yes")


def _parse_enabled(raw: str | None) -> bool:
    return (raw or "").strip().lower() in _TRUTHY


def _parse_endpoint(raw: str | None, name: str) -> str:
    value = (raw or "").strip() or DEFAULT_ENDPOINT
    if "://" not in value:
        value = f"http://{value}"
    parsed = urlparse(value)
    if parsed.scheme not in ("http", "https"):
        raise ValueError(
            f"{name} must use http:// or https:// (or host:port); got {value!r}"
        )
    try:
        port = parsed.port
    except ValueError as exc:
        raise ValueError(f"{name} has an invalid port: {value!r}") from exc
    if not parsed.hostname or port is None:
        raise ValueError(
            f"{name} must include a host and port, for example "
            f"http://localhost:4317; got {value!r}"
        )
    if parsed.path not in ("", "/") or parsed.params or parsed.query or parsed.fragment:
        raise ValueError(
            f"{name} must be a gRPC endpoint without a path or query; got {value!r}"
        )
    return f"{parsed.scheme}://{parsed.netloc}"


def _parse_headers(raw: str | None, name: str) -> dict[str, str]:
    value = (raw or "").strip()
    if not value:
        return {}
    try:
        parsed = json.loads(value)
    except json.JSONDecodeError as exc:
        raise ValueError(f"{name} is not valid JSON: {exc}") from exc
    if not isinstance(parsed, dict):
        raise ValueError(f"{name} must be a JSON object")
    return {str(key): str(item) for key, item in parsed.items()}


def _parse_sample_rate(raw: str | None, name: str) -> float:
    value = (raw or "").strip()
    if not value:
        return DEFAULT_SAMPLE_RATE
    try:
        rate = float(value)
    except ValueError as exc:
        raise ValueError(f"{name} must be a number between 0.0 and 1.0") from exc
    if not 0.0 <= rate <= 1.0:
        raise ValueError(f"{name} must be between 0.0 and 1.0; got {rate!r}")
    return rate


@dataclass(frozen=True)
class OtelSettings:
    """Resolved tracing settings for one agent."""

    enabled: bool
    endpoint: str = DEFAULT_ENDPOINT
    service_name: str = "agent"
    headers: dict[str, str] = field(default_factory=dict)
    sample_rate: float = DEFAULT_SAMPLE_RATE
    include_content: bool = False

    @classmethod
    def from_env(
        cls,
        prefix: str,
        *,
        default_service_name: str,
    ) -> "OtelSettings":
        """Read ``<PREFIX>_OTEL_*`` variables.

        Tracing is enabled by default: an unset ``<PREFIX>_OTEL_ENABLED`` opts
        in, and an explicit falsy value (for example ``0``) opts out. While
        disabled, the remaining variables are not parsed so an unused value
        cannot break startup.

        Prompt, completion, and tool content capture is off by default; set
        ``<PREFIX>_OTEL_INCLUDE_CONTENT`` to a truthy value to opt in.
        """
        base = f"{prefix}_OTEL"
        if not _parse_enabled(os.getenv(f"{base}_ENABLED", "1")):
            return cls(enabled=False, service_name=default_service_name)

        service_name = (
            os.getenv(f"{base}_SERVICE_NAME") or ""
        ).strip() or default_service_name
        return cls(
            enabled=True,
            endpoint=_parse_endpoint(
                os.getenv(f"{base}_ENDPOINT"), f"{base}_ENDPOINT"
            ),
            service_name=service_name,
            headers=_parse_headers(os.getenv(f"{base}_HEADERS"), f"{base}_HEADERS"),
            sample_rate=_parse_sample_rate(
                os.getenv(f"{base}_SAMPLE_RATE"), f"{base}_SAMPLE_RATE"
            ),
            include_content=_parse_enabled(
                os.getenv(f"{base}_INCLUDE_CONTENT")
            ),
        )
