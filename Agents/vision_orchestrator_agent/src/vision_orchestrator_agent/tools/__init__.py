"""Tools exposed to the orchestrator agent.

Only delegation tools live here: the camera and relay specialists keep their
own tool sets, prompts and histories.
"""

from vision_orchestrator_agent.tools._debug import log_tool_call
from vision_orchestrator_agent.tools.delegate import (
    ask_camera_agent,
    ask_relay_agent,
)

__all__ = [
    "ask_camera_agent",
    "ask_relay_agent",
    "log_tool_call",
]
