"""Environment parsing into typed settings.

This module only turns environment variables into validated dataclasses; it
performs no I/O and owns no hardware state.
"""

from __future__ import annotations

import json
import os
from dataclasses import dataclass, field

TRANSPORTS = ("http", "ble")

_DEFAULT_PROVIDER = "ollama"
_DEFAULT_MODEL = "qwen3.5:9b-mlx"
_DEFAULT_BASE_URL = "http://localhost:11434/v1"
_DEFAULT_API_KEY = "ollama"   # Ollama ignores it; the SDK wants it non-empty
_DEFAULT_THINKING_LEVEL = "low"


def _truthy(value: str) -> bool:
    return value.strip().lower() in ("1", "true", "yes")


def resolve_memory_enabled() -> bool:
    """Whether to keep short-term conversation memory (default: off)."""
    return _truthy(os.getenv("RELAY_AGENT_MEMORY_ENABLED", ""))


def resolve_transport(explicit: str | None = None) -> str:
    """Resolve the transport from an explicit value or RELAY_AGENT_TRANSPORT."""
    transport = (explicit or os.getenv("RELAY_AGENT_TRANSPORT", "http")).strip().lower()
    if transport not in TRANSPORTS:
        raise ValueError(
            f"RELAY_AGENT_TRANSPORT must be one of {', '.join(TRANSPORTS)}; "
            f"got {transport!r}"
        )
    return transport


@dataclass(frozen=True)
class ModelSettings:
    """Conversational model settings from RELAY_AGENT_* variables."""

    provider: str
    model_name: str
    base_url: str
    api_key: str
    temperature: float
    thinking_level: str
    extra_headers: dict[str, str] = field(default_factory=dict)

    @classmethod
    def from_env(cls) -> "ModelSettings":
        return cls(
            provider=os.getenv("RELAY_AGENT_PROVIDER", _DEFAULT_PROVIDER),
            model_name=os.getenv("RELAY_AGENT_MODEL", _DEFAULT_MODEL),
            base_url=os.getenv("RELAY_AGENT_BASE_URL") or _DEFAULT_BASE_URL,
            api_key=os.getenv("RELAY_AGENT_API_KEY") or _DEFAULT_API_KEY,
            temperature=float(os.getenv("RELAY_AGENT_TEMPERATURE", "0")),
            thinking_level=(
                os.getenv("RELAY_AGENT_THINKING_LEVEL") or _DEFAULT_THINKING_LEVEL
            ).strip() or _DEFAULT_THINKING_LEVEL,
            extra_headers=_extra_headers_from_env(),
        )


def _extra_headers_from_env() -> dict[str, str]:
    raw = os.getenv("RELAY_AGENT_EXTRA_HEADERS", "").strip()
    if not raw:
        return {}
    try:
        parsed = json.loads(raw)
    except json.JSONDecodeError as exc:
        raise ValueError(
            f"RELAY_AGENT_EXTRA_HEADERS is not valid JSON: {exc}"
        ) from exc
    if not isinstance(parsed, dict):
        raise ValueError("RELAY_AGENT_EXTRA_HEADERS must be a JSON object")
    return {str(key): str(value) for key, value in parsed.items()}


@dataclass(frozen=True)
class HttpSettings:
    """Connection settings for one ApiHTTP board."""

    host: str
    port: int = 80
    timeout: float = 5.0
    expected_id: str | None = None

    @classmethod
    def from_env(cls) -> "HttpSettings":
        host = os.getenv("RELAY_AGENT_HTTP_HOST", "").strip()
        if not host:
            raise ValueError(
                "RELAY_AGENT_HTTP_HOST is not set. Point it at the board, "
                "for example RELAY_AGENT_HTTP_HOST=192.168.1.16"
            )
        return cls(
            host=host,
            port=int(os.getenv("RELAY_AGENT_HTTP_PORT", "80")),
            timeout=float(os.getenv("RELAY_AGENT_HTTP_TIMEOUT", "5")),
            expected_id=os.getenv("RELAY_AGENT_DEVICE_ID") or None,
        )


@dataclass(frozen=True)
class BleSettings:
    """Connection settings for one ApiBLE device."""

    device_name: str = "ApiBLE"

    @classmethod
    def from_env(cls) -> "BleSettings":
        return cls(
            device_name=os.getenv("RELAY_AGENT_DEVICE", "ApiBLE"),
        )


@dataclass(frozen=True)
class StartupSettings:
    """Process-startup behaviour, kept separate from the model settings."""

    init_relays_off: bool = False

    @classmethod
    def from_env(cls) -> "StartupSettings":
        return cls(
            init_relays_off=_truthy(os.getenv("RELAY_AGENT_INIT_RELAYS_OFF", "")),
        )
