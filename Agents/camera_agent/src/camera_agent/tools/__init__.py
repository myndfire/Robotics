"""Tools exposed to the managed agent.

Each submodule owns a single tool concern:

    capture   → BLE camera snapshots (``take_picture`` / ``take_pictures`` / ``take_picture_with_flash``)
    capture_http → the same three tools over Wi-Fi (``*_http``)
    display_http → OLED line text over Wi-Fi (``set_display_line_http`` /
                   ``clear_display_line_http``)
    gpio_http → GPIO over Wi-Fi (``configure_pin_http`` / ``set_pin_http`` / ...)
    settings_http → camera settings over Wi-Fi (read, change, factory reset, flash hold)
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
from camera_agent.tools.display_http import (
    clear_display_line_http,
    set_display_line_http,
)
from camera_agent.tools.gpio import (
    configure_pin,
    read_pin,
    set_device,
    set_device_timed,
    set_pin,
    set_pin_timed,
)
from camera_agent.tools.settings_http import (
    get_camera_settings_http,
    reset_camera_settings_http,
    set_camera_settings_http,
    set_flash_http,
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
    "get_camera_settings_http",
    "set_camera_settings_http",
    "reset_camera_settings_http",
    "set_flash_http",
    "set_display_line_http",
    "clear_display_line_http",
    "log_tool_call",
]
