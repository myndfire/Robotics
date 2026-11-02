"""BLE client for the unified ApiBLE firmware service.

Usage:
    from embedded_system_services.api_ble import ApiBleClient

    client = ApiBleClient()
    await client.connect()
    await client.capture("photo.jpg")
    await client.gpio.set_timed(
        pin=14, value=0, duration_sec=5, final_value=1
    )
    await client.set_config(tenant_id="abc", user_id="xyz")
    await client.disconnect()
"""
from embedded_system_services.api_ble.client import (
    ApiBleClient,
    Capabilities,
    CommandResult,
    GpioController,
)

__all__ = ["ApiBleClient", "Capabilities", "CommandResult", "GpioController"]
