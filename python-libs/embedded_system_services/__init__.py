"""Host-side Python client library for ESP32-S3 embedded system services.

Subpackage:
    api_ble  — Unified BLE client for ApiBLE firmware (HardwareControl + Camera + Microphone + Speaker + Config)
"""

from embedded_system_services.api_ble import (
    ApiBleClient,
    Capabilities,
    CommandResult,
    GpioController,
)

__all__ = ["ApiBleClient", "Capabilities", "CommandResult", "GpioController"]
