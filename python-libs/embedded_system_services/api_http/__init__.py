"""HTTP client for ApiHTTP camera firmware.

Usage:
    from embedded_system_services.api_http import ApiHttpClient

    async with ApiHttpClient("192.168.1.42") as cam:
        info = await cam.info()
        jpeg = await cam.capture(flash=True)
        settings = await cam.settings()
        await cam.update_settings(quality=10, size="vga")
        new_id = await cam.rename("GARAGE")
        await cam.reboot()
        await cam.reset_wifi()
"""

from embedded_system_services.command_result import CommandResult
from embedded_system_services.api_http.client import (
    ApiHttpClient,
    ApiHttpError,
    CameraInfo,
    CameraSettings,
    DisplayController,
    GpioController,
)

__all__ = [
    "ApiHttpClient",
    "ApiHttpError",
    "CameraInfo",
    "CameraSettings",
    "CommandResult",
    "DisplayController",
    "GpioController",
]
