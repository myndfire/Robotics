"""Tools exposed to the managed agent.

Each submodule owns a single tool concern:

    capture   → BLE camera snapshots (``take_picture`` / ``take_pictures`` / ``take_picture_with_flash``)
    describe  → Vision model description (``describe_picture``)
    gpio      → GPIO control (``configure_pin`` / ``set_pin`` / ``read_pin`` /
                ``set_pin_timed`` / ``set_device`` / ``set_device_timed``)
    _debug    → Shared logging decorator (``log_tool_call``)

Import from the package level for convenience:

    from camera_agent.tools import (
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
"""

from camera_agent.tools.capture import (
    take_picture,
    take_pictures,
    take_picture_with_flash,
)
from camera_agent.tools.describe import describe_picture
from camera_agent.tools.gpio import (
    configure_pin,
    read_pin,
    set_device,
    set_device_timed,
    set_pin,
    set_pin_timed,
)
from camera_agent.tools._debug import log_tool_call

__all__ = [
    "take_picture",
    "take_pictures",
    "take_picture_with_flash",
    "describe_picture",
    "configure_pin",
    "set_pin",
    "read_pin",
    "set_pin_timed",
    "set_device",
    "set_device_timed",
    "log_tool_call",
]
