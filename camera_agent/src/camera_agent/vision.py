"""Vision model access for image description.

Counterpart to :mod:`camera_agent.agent_factory`. That module configures the
conversational model through ``ManagedAgent``; this module configures the vision
model the same way. Both read their model choice from the environment so
neither hardcodes a model name.

The prompt passed to ``agent.run()`` is a ``Sequence[UserContent]`` — a
``TextPart`` with the question, plus an ``ImageUrl`` pointing at the base64
encoded JPEG. ``ManagedAgent.run()`` accepts this because the upstream
``agent_harness`` has been widened to support multimodal prompts.
"""

from __future__ import annotations

import base64
import json
import os
from dataclasses import dataclass

from pydantic_ai.messages import ImageUrl

from agent_harness import ManagedAgent
from agent_harness.memory import MessageHistory
from agent_harness.model_config import ModelConfig
from agent_harness.prompts import StaticPrompts

_DEFAULT_MODEL = "gemma4:e4b-mlx"
_DEFAULT_PROVIDER = "ollama"
_DEFAULT_BASE_URL = "http://localhost:11434/v1"
_DEFAULT_THINKING_LEVEL = "low"

_DEFAULT_PROMPT = (
    "Describe what you see in this image. Be specific and factual. "
    "If the image is blurry, dark, or unclear, say so plainly instead of guessing."
)


def resolve_model() -> str:
    """Resolve which vision model to use.

    Returns:
        str: Model name from CAMERA_AGENT_VISION_MODEL, defaulting to
        gemma4:e4b-mlx on the local Ollama server.
    """
    return os.getenv("CAMERA_AGENT_VISION_MODEL", _DEFAULT_MODEL)


def resolve_provider() -> str:
    """Resolve the vision model provider.

    Returns:
        str: CAMERA_AGENT_VISION_PROVIDER, falling back to
        CAMERA_AGENT_PROVIDER, then "ollama".
    """
    return os.getenv(
        "CAMERA_AGENT_VISION_PROVIDER",
        os.getenv("CAMERA_AGENT_PROVIDER", _DEFAULT_PROVIDER),
    )


def resolve_base_url() -> str | None:
    """Resolve the vision model endpoint.

    Returns:
        str: CAMERA_AGENT_VISION_BASE_URL, falling back to
        CAMERA_AGENT_BASE_URL, then the local Ollama endpoint.
    """
    return (
        os.getenv("CAMERA_AGENT_VISION_BASE_URL")
        or os.getenv("CAMERA_AGENT_BASE_URL")
        or _DEFAULT_BASE_URL
    )


def resolve_api_key() -> str | None:
    """Resolve the API key for the vision model endpoint.

    Returns:
        str | None: CAMERA_AGENT_VISION_API_KEY, falling back to
        CAMERA_AGENT_API_KEY, or None when neither is set.
    """
    return (
        os.getenv("CAMERA_AGENT_VISION_API_KEY")
        or os.getenv("CAMERA_AGENT_API_KEY")
        or None
    )


def resolve_thinking_level() -> str:
    """Resolve the thinking level for the vision model.

    Returns:
        str: CAMERA_AGENT_VISION_THINKING_LEVEL, falling back to
        CAMERA_AGENT_THINKING_LEVEL, then "low".
    """
    return (
        os.getenv("CAMERA_AGENT_VISION_THINKING_LEVEL")
        or os.getenv("CAMERA_AGENT_THINKING_LEVEL")
        or _DEFAULT_THINKING_LEVEL
    ).strip() or _DEFAULT_THINKING_LEVEL


def resolve_extra_headers() -> dict[str, str]:
    """Resolve extra HTTP headers for the vision endpoint.

    Returns:
        dict[str, str]: CAMERA_AGENT_VISION_EXTRA_HEADERS, falling back to
        CAMERA_AGENT_EXTRA_HEADERS, both parsed as a JSON object, or empty.
    """
    raw = (
        os.getenv("CAMERA_AGENT_VISION_EXTRA_HEADERS")
        or os.getenv("CAMERA_AGENT_EXTRA_HEADERS")
        or ""
    ).strip()
    if not raw:
        return {}
    try:
        parsed = json.loads(raw)
    except json.JSONDecodeError as exc:
        raise ValueError(
            f"CAMERA_AGENT_EXTRA_HEADERS is not valid JSON: {exc}"
        ) from exc
    if not isinstance(parsed, dict):
        raise ValueError("CAMERA_AGENT_EXTRA_HEADERS must be a JSON object")
    return {str(key): str(value) for key, value in parsed.items()}


@dataclass
class VisionResult:
    """Outcome of a vision model request.

    Attributes:
        description: What the model reported seeing. Empty when ``ok`` is False.
        error:       Operator-actionable explanation of the failure. Empty when
                     ``ok`` is True.
    """

    description: str = ""
    error: str = ""

    @property
    def ok(self) -> bool:
        """Whether a description was produced.

        Returns:
            bool: True when a non-empty description is available.
        """
        return not self.error


def create_vision_agent() -> ManagedAgent:
    """Build a ManagedAgent for the vision model.

    Uses the same pattern as :func:`camera_agent.agent_factory.create_agent`,
    but configured for image description rather than conversation.

    Returns:
        ManagedAgent: Ready to run with a multimodal prompt.
    """
    model_settings: dict[str, object] = {
        "thinking": resolve_thinking_level(),
    }
    extra_headers = resolve_extra_headers()
    if extra_headers:
        model_settings["extra_headers"] = extra_headers

    return (
        ManagedAgent()
        .with_model(
            ModelConfig(
                provider=resolve_provider(),
                model_name=resolve_model(),
                base_url=resolve_base_url(),
                api_key=resolve_api_key(),
            )
        )
        .with_model_settings(model_settings)
        .with_prompts(
            StaticPrompts(
                "Describe the image factually. Say if unclear."
            )
        )
    )


async def describe_image(image_bytes: bytes, question: str = "") -> VisionResult:
    """Ask the vision model what is in an image.

    Args:
        image_bytes: Raw JPEG (or other model-supported format) content.
        question:    Specific question about the image. When empty, a general
                     factual description is requested.

    Returns:
        VisionResult: Description on success, or an operator-actionable error.
    """
    if not image_bytes:
        return VisionResult(error="No image data to describe (0 bytes).")

    agent = create_vision_agent()
    b64 = base64.b64encode(image_bytes).decode("ascii")
    prompt = [
        question.strip() or _DEFAULT_PROMPT,
        ImageUrl(url=f"data:image/jpeg;base64,{b64}"),
    ]

    try:
        result = await agent.run(
            prompt,
            MessageHistory(),
            "vision-session",
        )
    except Exception as exc:
        model = resolve_model()
        name = type(exc).__name__
        raw_detail = str(exc).strip()
        detail = f"{name}: {raw_detail}" if raw_detail else f"{name} (no message)"
        lowered = f"{name} {raw_detail}".lower()
        if "404" in raw_detail and "model" in raw_detail.lower():
            base_url = resolve_base_url() or _DEFAULT_BASE_URL
            return VisionResult(
                error=(
                    f"Vision model '{model}' returned 404. "
                    f"Confirm it is served at {base_url} "
                    f"(check: curl {base_url}/models)."
                )
            )
        if any(
            marker in lowered
            for marker in (
                "connecterror",
                "connecttimeout",
                "timeout",
                "timed out",
                "connection",
            )
        ):
            base_url = resolve_base_url() or _DEFAULT_BASE_URL
            return VisionResult(
                error=(
                    f"Could not reach the model server at {base_url} "
                    f"({detail}). Confirm it is running, or set "
                    f"CAMERA_AGENT_BASE_URL."
                )
            )
        return VisionResult(
            error=f"Vision model '{model}' failed: {detail}"
        )

    if not result.success:
        return VisionResult(
            error=f"Vision model '{resolve_model()}' returned an unsuccessful result."
        )

    description = (result.output or "").strip()
    if not description:
        return VisionResult(
            error=f"Vision model '{resolve_model()}' returned an empty description."
        )

    return VisionResult(description=description)
