"""Environment parsing for the orchestrator's own model and memory scope.

This module only turns ``VISION_ORCHESTRATOR_*`` variables into validated
settings. Specialist endpoint, model, vision, capture and relay settings are
owned and read by the specialists themselves.
"""

from __future__ import annotations

import json
import os
from dataclasses import dataclass, field

_DEFAULT_PROVIDER = "ollama"
_DEFAULT_MODEL = "qwen3.5:9b-mlx"
_DEFAULT_BASE_URL = "http://localhost:11434/v1"
_DEFAULT_API_KEY = "ollama"   # Ollama ignores it; the SDK wants it non-empty
_DEFAULT_THINKING_LEVEL = "low"


@dataclass(frozen=True)
class ModelSettings:
    """Conversational model settings from VISION_ORCHESTRATOR_* variables."""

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
            provider=os.getenv("VISION_ORCHESTRATOR_PROVIDER", _DEFAULT_PROVIDER),
            model_name=os.getenv("VISION_ORCHESTRATOR_MODEL", _DEFAULT_MODEL),
            base_url=os.getenv("VISION_ORCHESTRATOR_BASE_URL") or _DEFAULT_BASE_URL,
            api_key=os.getenv("VISION_ORCHESTRATOR_API_KEY") or _DEFAULT_API_KEY,
            temperature=float(os.getenv("VISION_ORCHESTRATOR_TEMPERATURE", "0")),
            thinking_level=(
                os.getenv("VISION_ORCHESTRATOR_THINKING_LEVEL") or _DEFAULT_THINKING_LEVEL
            ).strip() or _DEFAULT_THINKING_LEVEL,
            extra_headers=_extra_headers_from_env(),
        )


def _extra_headers_from_env() -> dict[str, str]:
    raw = os.getenv("VISION_ORCHESTRATOR_EXTRA_HEADERS", "").strip()
    if not raw:
        return {}
    try:
        parsed = json.loads(raw)
    except json.JSONDecodeError as exc:
        raise ValueError(
            f"VISION_ORCHESTRATOR_EXTRA_HEADERS is not valid JSON: {exc}"
        ) from exc
    if not isinstance(parsed, dict):
        raise ValueError("VISION_ORCHESTRATOR_EXTRA_HEADERS must be a JSON object")
    return {str(key): str(value) for key, value in parsed.items()}


def resolve_memory_enabled() -> bool:
    """Whether to keep short-term conversation memory (default: off)."""
    return os.getenv("VISION_ORCHESTRATOR_MEMORY_ENABLED", "").strip().lower() in (
        "1",
        "true",
        "yes",
    )


def resolve_conversation_id() -> str:
    """Conversation id that scopes session IDs when memory is enabled."""
    return (
        os.getenv("VISION_ORCHESTRATOR_CONVERSATION_ID") or "default"
    ).strip() or "default"
