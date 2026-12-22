"""Assembles a ManagedAgent with the camera and GPIO tools.

The transport is chosen once, at build time, from ``CAMERA_AGENT_TRANSPORT``
(default ``http``):

- ``http`` — ApiHTTP firmware over Wi-Fi: ``HttpDevice`` deps and the
  ``*_http`` tools.
- ``ble`` — ApiBLE firmware over Bluetooth: ``BleSession`` deps and the
  original BLE tools.

The two tool sets are separate modules and never collide by name, so a future
MCP server can register both and let the model choose. For now exactly one set
is registered per process, which also keeps the dependencies type simple.
"""

import json
import os

from agent_harness import ManagedAgent, Observability
from agent_harness.model_config import ModelConfig
from agent_harness.prompts import StaticPrompts
from agent_harness.tools import ToolRegistry

from camera_agent.ble import BleSession
from camera_agent.tools import (
    configure_pin,
    describe_picture,
    read_pin,
    set_device,
    set_device_timed,
    set_pin,
    set_pin_timed,
    take_picture,
    take_pictures,
    take_picture_with_flash,
)
from camera_agent.tools.gpio import describe_devices

TRANSPORTS = ("http", "ble")

# Local Ollama is the default backend. The two roles are separate models:
# a small text model for tool calling and a vision model for descriptions.
_DEFAULT_PROVIDER = "ollama"
_DEFAULT_MODEL = "qwen3.5:9b-mlx"
_DEFAULT_VISION_MODEL = "gemma4:e4b-mlx"
_DEFAULT_BASE_URL = "http://localhost:11434/v1"
_DEFAULT_API_KEY = "ollama"   # Ollama ignores it; the SDK wants it non-empty
_DEFAULT_THINKING_LEVEL = "low"


def resolve_provider() -> str:
    """Provider for the conversational model (default: ollama)."""
    return os.getenv("CAMERA_AGENT_PROVIDER", _DEFAULT_PROVIDER)


def resolve_model() -> str:
    """Model name for conversation and tool calling (default: qwen3.5:9b-mlx)."""
    return os.getenv("CAMERA_AGENT_MODEL", _DEFAULT_MODEL)


def resolve_base_url() -> str:
    """OpenAI-compatible endpoint (default: local Ollama on 11434)."""
    return os.getenv("CAMERA_AGENT_BASE_URL") or _DEFAULT_BASE_URL


def resolve_api_key() -> str:
    """API key for the endpoint; Ollama accepts any non-empty value."""
    return os.getenv("CAMERA_AGENT_API_KEY") or _DEFAULT_API_KEY


def resolve_thinking_level() -> str:
    """Reasoning/thinking effort for the conversational model (default: low)."""
    return (
        os.getenv("CAMERA_AGENT_THINKING_LEVEL") or _DEFAULT_THINKING_LEVEL
    ).strip() or _DEFAULT_THINKING_LEVEL


def resolve_memory_enabled() -> bool:
    """Whether to keep short-term conversation memory (default: off)."""
    return os.getenv("CAMERA_AGENT_MEMORY_ENABLED", "").strip().lower() in (
        "1",
        "true",
        "yes",
    )


def resolve_extra_headers() -> dict[str, str]:
    """Extra HTTP headers for the model endpoint, as a JSON object (default: none)."""
    raw = os.getenv("CAMERA_AGENT_EXTRA_HEADERS", "").strip()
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


def _transport(explicit: str | None) -> str:
    transport = (explicit or os.getenv("CAMERA_AGENT_TRANSPORT", "http")).strip().lower()
    if transport not in TRANSPORTS:
        raise ValueError(
            f"CAMERA_AGENT_TRANSPORT must be one of {', '.join(TRANSPORTS)}; "
            f"got {transport!r}"
        )
    return transport


def _prompt(transport: str, names: dict[str, str]) -> str:
    """Build the system prompt with the active transport's tool names."""
    if transport == "http":
        target = "an ESP32-S3 camera and GPIO board over Wi-Fi (ApiHTTP)"
        gpio_hint = (
            "If a GPIO tool reports an error, check that the board is reachable "
            "at CAMERA_AGENT_HTTP_HOST and that /gpio/state answers."
        )
    else:
        target = "an ESP32-S3 BLE device (ApiBLE)"
        gpio_hint = (
            "If a GPIO tool reports that the HardwareControl service is "
            "unavailable, tell the user to reflash the ApiBLE firmware."
        )

    take = names["take_picture"]
    many = names["take_pictures"]
    flash = names["take_picture_with_flash"]
    configure = names["configure_pin"]
    set_pin_name = names["set_pin"]
    read = names["read_pin"]
    timed = names["set_pin_timed"]
    device = names["set_device"]
    device_timed = names["set_device_timed"]

    settings_rules = ""
    per_shot_rules = ""
    if transport == "http":
        get_settings = names.get("get_settings", "get_camera_settings_http")
        set_settings = names.get("set_settings", "set_camera_settings_http")
        reset_settings = names.get("reset_settings", "reset_camera_settings_http")
        flash_hold = names.get("set_flash", "set_flash_http")
        per_shot_rules = (
            f"Each {take} call takes one photo, like one shutter press on a "
            "regular camera. For multiple photos with different settings or "
            "exposures (for example different shutter values), call "
            f"{take} once per photo with a distinct output_path and an "
            'explicit settings object, e.g. settings={"aec": false, '
            '"shutter": 100, "gain": 20}. Do not use '
            f"{set_settings} for those per-shot values.\n"
            f"When {take} receives a settings object, that object is posted "
            "as-is before the shot and replaces the individual exposure "
            "arguments for that shot.\n"
        )
        settings_rules = (
            f"To read the camera settings, call {get_settings}.\n"
            f"To change how a picture looks, call {set_settings} with only the "
            "fields the request implies, then take the photo.\n"
            "When the request is relative (brighter, darker, sharper, smaller "
            f"file), call {get_settings} first and step from the current value. "
            "If it is already at its limit, adjust exposure or tell the user "
            "instead of repeating the same value.\n"
            "If the user says the result is still too dark, bright, blurry or "
            "noisy after a capture, change one more step or switch to the "
            "exposure controls; never repeat the same value and claim it "
            "improved.\n"
            "Translate qualitative requests literally:\n"
            "  brighter -> raise brightness by 1 or 2 (max 2); darker -> lower it by 1 or 2 (min -2);\n"
            "  sharper/more detail -> lower quality number and/or larger size;\n"
            "  smaller file/faster -> higher quality number and/or smaller size;\n"
            "  less motion blur -> take the photo with aec=false, a lower shutter "
            "and higher gain (pass them to the capture tool);\n"
            "  black and white -> effect=2; sepia -> 6; negative -> 1;\n"
            "  warmer/indoor -> wb=home or office; daylight -> sunny; "
            "overcast -> cloudy;\n"
            "  mirror -> hflip=true; upside down -> vflip=true.\n"
            "Settings are stored in NVS and survive reboots; say so when "
            "relevant.\n"
            "Capture tools leave stored NVS settings unchanged unless you "
            "pass exposure arguments (aec/shutter/gain) or a settings object. "
            "For a plain photo, call the capture tool with no settings. For "
            "brightness, size, quality, wb, effect or flips, use the settings "
            "tool, which persists the change.\n"
            f"{reset_settings} resets the camera to factory settings immediately "
            "and applies them; the next photo uses them.\n"
            f"To keep the flash lit across several photos, call "
            f"{flash_hold}(on=True) before them and {flash_hold}(on=False) "
            f"afterwards. For a single flash photo use {flash} instead.\n"
        )

    if transport == "http":
        multi_rules = (
            f"To capture multiple normal photos with the same settings and a "
            f"delay, call {many} exactly once with count and interval_sec. Do "
            f"not call {take} repeatedly for identical shots when the user "
            "specifies a count or delay.\n"
            f"{per_shot_rules}"
            "For one photo, call one capture tool. For multiple photos with "
            f"different per-photo settings, call {take} once per photo with a "
            "distinct output_path and an explicit settings object as described "
            "above.\n"
        )
    else:
        multi_rules = (
            f"To capture multiple normal photos, call {many} exactly once "
            "with count and interval_sec. Do not call "
            f"{take} repeatedly when the user specifies a count or delay.\n"
            "Never call more than one capture tool for the same request.\n"
        )

    display_rules = ""
    if transport == "http":
        set_display = names.get("set_display", "set_display_line_http")
        clear_display = names.get("clear_display", "clear_display_line_http")
        display_rules = (
            f"To show text on the board's OLED, call {set_display} with line "
            "0-3, text, and optionally font small/medium/large.\n"
            f"To blank a line, call {clear_display} with line 0-3.\n"
            "Any line may be used. Lines 0 and 1 are also used by the Wi-Fi "
            "station IP and setup AP address and may be rewritten when those "
            "addresses change; lines 2 and 3 are free for custom text.\n"
            "Never use a line outside 0-3.\n"
        )

    return (
        f"You are a camera and GPIO assistant for {target}.\n"
        "Call tools immediately without narrating your plan.\n"
        f"To capture a normal photo, call {take} exactly once.\n"
        f"{multi_rules}"
        f"{many} never uses flash.\n"
        f"Call {flash} ONLY when the user explicitly asks to use or turn on "
        "the flash. Never infer flash from low light.\n"
        f"If the user asks to turn the flash on and take a photo, call "
        f"{flash} exactly once.\n"
        "Never claim a delay unless a tool enforced it.\n"
        "If the user asks for a photo, call the matching capture tool; "
        "never claim you cannot take one.\n"
        "Never claim you cannot control the flash; use the appropriate tool.\n"
        f"{settings_rules}"
        f"{display_rules}"
        "To answer anything about an existing file, call describe_picture on "
        "that file only. Never call a capture tool in this case.\n"
        "Only when asked to both capture and describe, call the appropriate "
        "capture tool then describe_picture.\n"
        "You cannot see images. Use describe_picture to learn what is in a "
        "photo, then answer the user's question using only facts from that "
        "description. Do not add details not present in the description.\n"
        f"To configure a GPIO pin mode, call {configure} with the pin and "
        "mode ('out', 'in', or 'ain').\n"
        f"To drive a GPIO output, call {set_pin_name} with the pin and 1 "
        f"(HIGH) or 0 (LOW). {set_pin_name} configures the pin as an output "
        "automatically.\n"
        f"To read a GPIO pin, call {configure} first with mode 'in' for a "
        f"digital read or 'ain' for an analog read, then call {read}.\n"
        f"To turn a named device on or off indefinitely, call {device} "
        "exactly once with on=true or on=false.\n"
        f"To set a named device for a duration and then to a final state, "
        f"call {device_timed} exactly once with on, duration_sec, and "
        "final_on. Both on and final_on are required.\n"
        f"To set a raw GPIO pin for a duration and then to a final level, "
        f"call {timed} exactly once with value, duration_sec, and "
        "final_value. Both value and final_value are required.\n"
        "If the user does not state the final state for a timed action, ask "
        "the user; never guess the final state.\n"
        f"Never emulate timed control with multiple {set_pin_name}, {device}, "
        "or other calls. One timed tool call must cover the whole action.\n"
        "The device owns the timer and applies the final state; do not claim "
        "the final state already happened unless a read confirms it.\n"
        "Never guess a pin for a named device; if it is not listed below, "
        "ask the user which pin and mode to use.\n"
        "Never claim you cannot control GPIO. "
        f"{gpio_hint}\n"
        "For the camera flash, use the flash capture tool, not GPIO tools.\n"
    )


def create_agent(
    transport: str | None = None,
    observability: Observability | None = None,
) -> ManagedAgent:
    """Build a ManagedAgent for the selected transport.

    Environment:
        CAMERA_AGENT_TRANSPORT      — "http" (default) or "ble"
        CAMERA_AGENT_HTTP_HOST      — camera address for HTTP mode
        CAMERA_AGENT_HTTP_PORT      — HTTP port (default 80)
        CAMERA_AGENT_CAMERA_ID      — optional expected_id check (HTTP)
        CAMERA_AGENT_DEVICE         — BLE device name (default ApiBLE)
        CAMERA_AGENT_PROVIDER/MODEL/BASE_URL/API_KEY/TEMPERATURE — LLM settings
                                      (defaults: ollama, qwen3.5:9b-mlx,
                                      http://localhost:11434/v1)
        CAMERA_AGENT_EXTRA_HEADERS  — extra endpoint headers (JSON object)
        CAMERA_AGENT_THINKING_LEVEL — thinking level (default: low)
        CAMERA_AGENT_GPIO_DEVICES   — named GPIO devices (JSON)
        CAMERA_AGENT_OTEL_*         — per-agent OTEL trace settings
    """
    mode = _transport(transport)

    provider = resolve_provider()
    model = resolve_model()
    base_url = resolve_base_url()
    api_key = resolve_api_key()
    temperature = float(os.getenv("CAMERA_AGENT_TEMPERATURE", "0"))
    thinking = resolve_thinking_level()

    if mode == "http":
        from camera_agent.http import HttpDevice
        from camera_agent.tools.capture_http import (
            take_picture_http,
            take_pictures_http,
            take_picture_with_flash_http,
        )
        from camera_agent.tools.display_http import (
            clear_display_line_http,
            set_display_line_http,
        )
        from camera_agent.tools.gpio_http import (
            configure_pin_http,
            read_pin_http,
            set_device_http,
            set_device_timed_http,
            set_pin_http,
            set_pin_timed_http,
        )
        from camera_agent.tools.settings_http import (
            get_camera_settings_http,
            reset_camera_settings_http,
            set_camera_settings_http,
            set_flash_http,
        )

        deps_type = HttpDevice
        names = {
            "take_picture": "take_picture_http",
            "take_pictures": "take_pictures_http",
            "take_picture_with_flash": "take_picture_with_flash_http",
            "configure_pin": "configure_pin_http",
            "set_pin": "set_pin_http",
            "read_pin": "read_pin_http",
            "set_pin_timed": "set_pin_timed_http",
            "set_device": "set_device_http",
            "set_device_timed": "set_device_timed_http",
            "get_settings": "get_camera_settings_http",
            "set_settings": "set_camera_settings_http",
            "reset_settings": "reset_camera_settings_http",
            "set_flash": "set_flash_http",
            "set_display": "set_display_line_http",
            "clear_display": "clear_display_line_http",
        }
        tools = (
            take_picture_http,
            take_pictures_http,
            take_picture_with_flash_http,
            describe_picture,
            configure_pin_http,
            set_pin_http,
            read_pin_http,
            set_pin_timed_http,
            set_device_http,
            set_device_timed_http,
            get_camera_settings_http,
            set_camera_settings_http,
            reset_camera_settings_http,
            set_flash_http,
            set_display_line_http,
            clear_display_line_http,
        )
    else:
        deps_type = BleSession
        names = {
            "take_picture": "take_picture",
            "take_pictures": "take_pictures",
            "take_picture_with_flash": "take_picture_with_flash",
            "configure_pin": "configure_pin",
            "set_pin": "set_pin",
            "read_pin": "read_pin",
            "set_pin_timed": "set_pin_timed",
            "set_device": "set_device",
            "set_device_timed": "set_device_timed",
        }
        tools = (
            take_picture,
            take_pictures,
            take_picture_with_flash,
            describe_picture,
            configure_pin,
            set_pin,
            read_pin,
            set_pin_timed,
            set_device,
            set_device_timed,
        )

    system_prompt = _prompt(mode, names)
    device_section = describe_devices()
    if device_section:
        system_prompt += device_section + "\n"

    model_settings: dict[str, object] = {
        "temperature": temperature,
        "parallel_tool_calls": False,
        "thinking": thinking,
    }
    extra_headers = resolve_extra_headers()
    if extra_headers:
        model_settings["extra_headers"] = extra_headers

    agent = (
        ManagedAgent(deps_type=deps_type)
        .with_model(
            ModelConfig(
                provider=provider,
                model_name=model,
                base_url=base_url,
                api_key=api_key,
            )
        )
        .with_model_settings(model_settings)
        .with_tools(ToolRegistry().add_many(*tools))
        .with_prompts(StaticPrompts(system_prompt))
    )
    if observability is not None:
        agent = agent.with_observability(observability)
    agent.get_agent().name = "camera"
    return agent
