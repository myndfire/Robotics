"""Delegation tools: the orchestrator's only access to the specialists.

Each tool hands a plain-language task to one specialist handle. The specialist
owns its board settings, session, lock, prompt, tools and optional private
memory; only the final text report reaches the orchestrator.
"""

from __future__ import annotations

from pydantic_ai import RunContext

from vision_orchestrator_agent.deps import OrchestratorDeps
from vision_orchestrator_agent.tools._debug import log_tool_call


@log_tool_call
async def ask_camera_agent(
    ctx: RunContext[OrchestratorDeps],
    task: str,
) -> str:
    """Delegate a task to the camera specialist.

    Use for anything involving the camera or the display: taking photos,
    describing what the camera sees, changing camera settings, reading GPIO, or
    writing text on the OLED. Do not use this for relays.

    Args:
        task: A clear, self-contained request for the camera specialist, in
            plain language. Include any detail it needs to act.

    Returns:
        str: The camera specialist's report, or an error message.
    """
    return await ctx.deps.camera.ask(task, ctx.deps.conversation_id)


@log_tool_call
async def ask_relay_agent(
    ctx: RunContext[OrchestratorDeps],
    task: str,
) -> str:
    """Delegate a task to the relay specialist.

    Use for anything involving relays: listing their state, switching one on
    or off, running a timed action, or turning every relay off. Do not use this
    for the camera.

    Args:
        task: A clear, self-contained request for the relay specialist, in
            plain language. Use relay names, never GPIO pins.

    Returns:
        str: The relay specialist's report, or an error message.
    """
    return await ctx.deps.relay.ask(task, ctx.deps.conversation_id)
