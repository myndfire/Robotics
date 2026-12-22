"""Assembles the thin orchestrator ManagedAgent.

The orchestrator has two delegation tools and a prompt that only says when to
use them. Camera and relay knowledge lives in the specialists, not here.
"""

from __future__ import annotations

from agent_harness import ManagedAgent, Observability
from agent_harness.model_config import ModelConfig
from agent_harness.prompts import StaticPrompts
from agent_harness.tools import ToolRegistry

from vision_orchestrator_agent.config import ModelSettings
from vision_orchestrator_agent.deps import OrchestratorDeps
from vision_orchestrator_agent.tools import ask_camera_agent, ask_relay_agent

_PROMPT = """\
You are the orchestrator for a robot that has a camera and relays.
You do not operate the camera or the relays yourself. Delegate every hardware
task to the right specialist.

Tools:
- ask_camera_agent(task): for anything involving the camera or the display —
  photos, describing what the camera sees, camera settings, or OLED text.
- ask_relay_agent(task): for anything involving relays — listing state,
  switching on or off, timed actions, or turning everything off.

Rules:
1. For any question about the scene, delegate to the camera specialist first,
   then answer using only facts from its report. Never invent what the camera
   saw.
2. For any relay action, delegate using relay names. You do not know pins and
   must never guess one.
3. You do not know camera setting names. Describe the goal ("make it brighter",
   "less motion blur") and let the camera specialist choose.
4. For a conditional action ("if you see X, turn on Y"), first ask the camera
   specialist to observe and report, then act only if its report supports it.
5. Never claim an action succeeded unless the specialist confirmed it.
6. A timed relay action is owned by the device. Do not claim the final state
   happened until a follow-up confirms it.
7. If a specialist reports an error, relay it plainly. Do not retry blindly.
"""


def create_agent(
    settings: ModelSettings | None = None,
    observability: Observability | None = None,
) -> ManagedAgent:
    """Build the orchestrator ManagedAgent.

    Environment:
        VISION_ORCHESTRATOR_PROVIDER/MODEL/BASE_URL/API_KEY/TEMPERATURE —
            LLM settings (defaults: ollama, qwen3.5:9b-mlx,
            http://localhost:11434/v1)
        VISION_ORCHESTRATOR_THINKING_LEVEL — thinking level (default: low)
        VISION_ORCHESTRATOR_EXTRA_HEADERS — extra endpoint headers (JSON object)
        VISION_ORCHESTRATOR_OTEL_* — per-agent OTEL trace settings
    """
    model = settings or ModelSettings.from_env()

    model_settings: dict[str, object] = {
        "temperature": model.temperature,
        "parallel_tool_calls": False,
        "thinking": model.thinking_level,
    }
    if model.extra_headers:
        model_settings["extra_headers"] = model.extra_headers

    agent = (
        ManagedAgent(deps_type=OrchestratorDeps)
        .with_model(
            ModelConfig(
                provider=model.provider,
                model_name=model.model_name,
                base_url=model.base_url,
                api_key=model.api_key,
            )
        )
        .with_model_settings(model_settings)
        .with_tools(ToolRegistry().add_many(ask_camera_agent, ask_relay_agent))
        .with_prompts(StaticPrompts(_PROMPT))
    )
    if observability is not None:
        agent = agent.with_observability(observability)
    agent.get_agent().name = "orchestrator"
    return agent
