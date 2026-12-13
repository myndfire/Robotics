"""Host-side Python client library for ESP32-S3 embedded system services.

Subpackages:
    api_ble   — BLE client for ApiBLE firmware (HardwareControl + Camera + Microphone + Speaker + Config)
    api_http  — HTTP client for ApiHTTP camera firmware (stills, settings, identity, admin)
"""

from embedded_system_services.api_ble import (
    ApiBleClient,
    Capabilities,
    CommandResult,
    GpioController,
)
from embedded_system_services.api_http import (
    ApiHttpClient,
    ApiHttpError,
    CameraInfo,
    CameraSettings,
)

__all__ = [
    "ApiBleClient",
    "ApiHttpClient",
    "ApiHttpError",
    "CameraInfo",
    "CameraSettings",
    "Capabilities",
    "CommandResult",
    "GpioController",
]
