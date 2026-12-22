"""Assembles a ManagedAgent with the relay tools.

The transport is chosen once, at build time, from ``RELAY_AGENT_TRANSPORT``
(default ``http``):

- ``http`` — ApiHTTP firmware over Wi-Fi: ``HttpSession`` deps and the
  ``*_http`` relay tools.
- ``ble`` — ApiBLE firmware over Bluetooth: ``BleSession`` deps and the
  unsuffixed BLE relay tools.

Only the relay-focused tool set is registered: list, set, timed set, all off.
A separate gpio_agent will own raw GPIO tools later.
"""

from agent_harness import ManagedAgent, Observability
from agent_harness.model_config import ModelConfig
from agent_harness.prompts import StaticPrompts
from agent_harness.tools import ToolRegistry

from relay_agent.ble import BleSession
from relay_agent.config import ModelSettings, resolve_transport
from relay_agent.relays import RelayRegistry
from relay_agent.tools import (
    all_relays_off,
    list_relays,
    set_relay,
    set_relay_timed,
)


def _prompt(transport: str, names: dict[str, str]) -> str:
    """Build the system prompt with the active transport's tool names."""
    if transport == "http":
        target = "an ESP32-S3 relay board over Wi-Fi (ApiHTTP)"
        hint = (
            "If a relay tool reports an error, check that the board is reachable "
            "at RELAY_AGENT_HTTP_HOST and that /gpio/state answers."
        )
    else:
        target = "an ESP32-S3 relay board over Bluetooth (ApiBLE)"
        hint = (
            "If a relay tool reports that the HardwareControl service is "
            "unavailable, tell the user to reflash the ApiBLE firmware."
        )

    list_name = names["list_relays"]
    set_name = names["set_relay"]
    timed_name = names["set_relay_timed"]
    all_off_name = names["all_relays_off"]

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
        f"You are a relay control assistant for {target}.\n"
        "Call tools immediately without narrating your plan.\n"
        "Only the relays listed under Known relays are available. Never guess "
        "a pin or invent a relay name.\n"
        f"If the user names a relay that is not listed, call {list_name} to "
        "show the configured relays or ask which relay they mean.\n"
        f"To turn a relay on or off, call {set_name} exactly once with the "
        "relay name and on=true or on=false.\n"
        f"To hold a relay in a state for a duration and then set a final "
        f"state, call {timed_name} exactly once with on, duration_sec, and "
        "final_on. Both on and final_on are required.\n"
        "If the user asks for a timed action but does not state the final "
        "state, ask the user; never guess the final state.\n"
        f"Never emulate a timed action with multiple {set_name} calls. One "
        f"{timed_name} call must cover the whole action.\n"
        "The device owns the timer and applies the final state; do not claim "
        f"the final state already happened unless {list_name} confirms it.\n"
        f"To check whether a relay is on or off, call {list_name}.\n"
        "A relay reported as not configured yet has not been driven since "
        f"boot; call {set_name} once to configure it.\n"
        f"To turn every relay off, call {all_off_name} exactly once. Use it "
        "for \"turn everything off\", \"shut all relays\", or an emergency "
        "stop.\n"
        "Never claim you cannot control relays. "
        f"{display_rules}"
        f"{hint}\n"
    )


def create_agent(
    transport: str | None = None,
    registry: RelayRegistry | None = None,
    observability: Observability | None = None,
) -> ManagedAgent:
    """Build a ManagedAgent for the selected transport.

    Environment:
        RELAY_AGENT_TRANSPORT      — "http" (default) or "ble"
        RELAY_AGENT_RELAYS         — named relays (JSON)
        RELAY_AGENT_RESERVED_PINS  — optional comma-separated reserved pins
        RELAY_AGENT_PROVIDER/MODEL/BASE_URL/API_KEY/TEMPERATURE — LLM settings
                                      (defaults: ollama, qwen3.5:9b-mlx,
                                      http://localhost:11434/v1)
        RELAY_AGENT_EXTRA_HEADERS  — extra endpoint headers (JSON object)
        RELAY_AGENT_THINKING_LEVEL — thinking level (default: low)
        RELAY_AGENT_OTEL_*         — per-agent OTEL trace settings
    """
    mode = resolve_transport(transport)
    model = ModelSettings.from_env()
    if registry is None:
        registry = RelayRegistry.from_env()

    if mode == "http":
        from relay_agent.http import HttpSession
        from relay_agent.tools.display_http import (
            clear_display_line_http,
            set_display_line_http,
        )
        from relay_agent.tools.relays_http import (
            all_relays_off_http,
            list_relays_http,
            set_relay_http,
            set_relay_timed_http,
        )

        deps_type = HttpSession
        names = {
            "list_relays": "list_relays_http",
            "set_relay": "set_relay_http",
            "set_relay_timed": "set_relay_timed_http",
            "all_relays_off": "all_relays_off_http",
            "set_display": "set_display_line_http",
            "clear_display": "clear_display_line_http",
        }
        tools = (
            list_relays_http,
            set_relay_http,
            set_relay_timed_http,
            all_relays_off_http,
            set_display_line_http,
            clear_display_line_http,
        )
    else:
        deps_type = BleSession
        names = {
            "list_relays": "list_relays",
            "set_relay": "set_relay",
            "set_relay_timed": "set_relay_timed",
            "all_relays_off": "all_relays_off",
        }
        tools = (
            list_relays,
            set_relay,
            set_relay_timed,
            all_relays_off,
        )

    system_prompt = _prompt(mode, names)
    system_prompt += registry.describe() + "\n"

    model_settings: dict[str, object] = {
        "temperature": model.temperature,
        "parallel_tool_calls": False,
        "thinking": model.thinking_level,
    }
    if model.extra_headers:
        model_settings["extra_headers"] = model.extra_headers

    agent = (
        ManagedAgent(deps_type=deps_type)
        .with_model(
            ModelConfig(
                provider=model.provider,
                model_name=model.model_name,
                base_url=model.base_url,
                api_key=model.api_key,
            )
        )
        .with_model_settings(model_settings)
        .with_tools(ToolRegistry().add_many(*tools))
        .with_prompts(StaticPrompts(system_prompt))
    )
    if observability is not None:
        agent = agent.with_observability(observability)
    agent.get_agent().name = "relay"
    return agent
