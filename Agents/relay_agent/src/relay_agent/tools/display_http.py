"""HTTP OLED display tools (ApiHTTP firmware).

The board's four-line OLED can be written by any agent. Each line is numbered
0-3 and there is no line ownership: any tool call may use any line. Lines 0 and
1 are also used by the Wi-Fi station IP and setup AP address and may be
rewritten when those addresses change; lines 2 and 3 are free for custom text.
"""

from __future__ import annotations

from typing import Literal

from pydantic_ai import RunContext

from relay_agent.http import HttpSession, format_device_error
from relay_agent.tools._debug import log_tool_call


@log_tool_call
async def set_display_line_http(
    ctx: RunContext[HttpSession],
    line: int,
    text: str,
    font: Literal["small", "medium", "large"] = "medium",
) -> str:
    """Write text to one line of the board's OLED display over Wi-Fi.

    The display has four lines numbered 0-3. Any line can be used. Lines 0 and
    1 are also used by the Wi-Fi station IP and setup AP address and may be
    overwritten when those addresses change; lines 2 and 3 are free for custom
    text.

    Args:
        line: Display line 0-3.
        text: Text to show; at most 95 characters.
        font: Text size: "small", "medium" (default), or "large".

    Returns:
        str: Confirmation or an explanation of the error.
    """
    try:
        async with ctx.deps.session() as client:
            result = await client.display.set(line, text, font)
    except Exception as exc:
        return format_device_error(ctx.deps, exc)

    if not result.ok:
        return (
            f"Could not set display line {line}: "
            f"{result.error or 'unknown error'}"
        )
    return f"Display line {line} set to {text!r} ({font})."


@log_tool_call
async def clear_display_line_http(
    ctx: RunContext[HttpSession],
    line: int,
) -> str:
    """Blank one line of the board's OLED display over Wi-Fi.

    Args:
        line: Display line 0-3.

    Returns:
        str: Confirmation or an explanation of the error.
    """
    try:
        async with ctx.deps.session() as client:
            result = await client.display.clear(line)
    except Exception as exc:
        return format_device_error(ctx.deps, exc)

    if not result.ok:
        return (
            f"Could not clear display line {line}: "
            f"{result.error or 'unknown error'}"
        )
    return f"Display line {line} cleared."
