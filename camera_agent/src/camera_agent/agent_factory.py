"""Assembles a ManagedAgent with the camera and GPIO tools."""

import os

from agent_harness import ManagedAgent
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


def create_agent() -> ManagedAgent:
    """Build and return a ManagedAgent configured for camera and GPIO control.

    Reads configuration from environment variables:
        CAMERA_AGENT_PROVIDER       — LLM provider (default: openai)
        CAMERA_AGENT_MODEL          — main model name
                                      (default: Qwen3-VL-4B-Instruct-4bit)
        CAMERA_AGENT_BASE_URL       — OpenAI-compatible endpoint, e.g.
                                      http://localhost:8000/v1 for vLLM
        CAMERA_AGENT_API_KEY        — API key for the endpoint (optional)
        CAMERA_AGENT_VISION_MODEL   — vision model used by describe_picture
                                      (default: Qwen3-VL-4B-Instruct-4bit,
                                      read inside the tool)
        CAMERA_AGENT_GPIO_DEVICES   — JSON map of named GPIO devices used by
                                      set_device, e.g.
                                      {"motor":{"pin":14,"active_high":true}}

    The main model handles conversation and tool calling. describe_picture
    delegates to the vision model, which receives the actual JPEG bytes, so
    any description of a photo must come from that tool rather than from the
    main model. A multimodal model such as Qwen3-VL can serve both roles.
    GPIO commands are deterministic and use the HC00 HardwareControl JSON
    service. Timed sets are executed by the ESP32; the host schedules and
    returns. The main model calls the GPIO tools directly instead of
    delegating to a specialist agent.
    """
    provider = os.getenv("CAMERA_AGENT_PROVIDER", "openai")
    model = os.getenv("CAMERA_AGENT_MODEL", "Qwen3-VL-4B-Instruct-4bit")
    base_url = os.getenv("CAMERA_AGENT_BASE_URL") or None
    api_key = os.getenv("CAMERA_AGENT_API_KEY") or None
    temperature = float(os.getenv("CAMERA_AGENT_TEMPERATURE", "0"))

    system_prompt = (
        "You are a camera and GPIO assistant for an ESP32-S3 BLE device.\n"
        "Call tools immediately without narrating your plan.\n"
        "To capture a normal photo, call take_picture exactly once.\n"
        "To capture multiple normal photos, call take_pictures exactly once "
        "with count and interval_sec. Do not call take_picture repeatedly "
        "when the user specifies a count or delay.\n"
        "take_pictures never uses flash.\n"
        "Call take_picture_with_flash ONLY when the user explicitly asks "
        "to use or turn on the flash. Never infer flash from low light.\n"
        "If the user asks to turn the flash on and take a photo, call "
        "take_picture_with_flash exactly once.\n"
        "Never call more than one capture tool for the same request.\n"
        "Never claim a delay unless a tool enforced it.\n"
        "If the user asks for a photo, call the matching capture tool; "
        "never claim you cannot take one.\n"
        "Never claim you cannot control the flash; use the appropriate tool.\n"
        "To answer anything about an existing file, call describe_picture on "
        "that file only. Never call a capture tool in this case.\n"
        "Only when asked to both capture and describe, call the appropriate "
        "capture tool then describe_picture.\n"
        "You cannot see images. Use describe_picture to learn what is in a "
        "photo, then answer the user's question using only facts from that "
        "description. Do not add details not present in the description.\n"
        "To configure a GPIO pin mode, call configure_pin with the pin and "
        "mode ('out', 'in', or 'ain').\n"
        "To drive a GPIO output, call set_pin with the pin and 1 (HIGH) or "
        "0 (LOW). set_pin configures the pin as an output automatically.\n"
        "To read a GPIO pin, call configure_pin first with mode 'in' for a "
        "digital read or 'ain' for an analog read, then call read_pin.\n"
        "To turn a named device on or off indefinitely, call set_device "
        "exactly once with on=true or on=false.\n"
        "To set a named device for a duration and then to a final state, "
        "call set_device_timed exactly once with on, duration_sec, and "
        "final_on. Both on and final_on are required.\n"
        "To set a raw GPIO pin for a duration and then to a final level, "
        "call set_pin_timed exactly once with value, duration_sec, and "
        "final_value. Both value and final_value are required.\n"
        "If the user does not state the final state for a timed action, ask "
        "the user; never guess the final state.\n"
        "Never emulate timed control with multiple set_pin, set_device, or "
        "other calls. One timed tool call must cover the whole action.\n"
        "The device owns the timer and applies the final state; do not claim "
        "the final state already happened unless read_pin confirms it.\n"
        "Never guess a pin for a named device; if it is not listed below, "
        "ask the user which pin and mode to use.\n"
        "Never claim you cannot control GPIO. If a GPIO tool reports the "
        "HardwareControl service is unavailable, tell the user to reflash "
        "the ApiBLE firmware.\n"
        "For the camera flash, use take_picture_with_flash, not GPIO tools.\n"
    )

    device_section = describe_devices()
    if device_section:
        system_prompt += device_section + "\n"

    return (
        ManagedAgent(deps_type=BleSession)
        .with_model(
            ModelConfig(
                provider=provider,
                model_name=model,
                base_url=base_url,
                api_key=api_key,
            )
        )
        .with_model_settings({
            "temperature": temperature,
            "parallel_tool_calls": False,
        })
        .with_tools(ToolRegistry().add_many(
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
        ))
        .with_prompts(StaticPrompts(system_prompt))
    )
