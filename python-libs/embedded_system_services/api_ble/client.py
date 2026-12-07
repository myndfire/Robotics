"""
ApiBleClient — Unified BLE client for the ApiBLE firmware app.

Communicates with an ESP32-S3 running the ApiBLE app over BLE.
Provides access to:
  - HardwareControl (HC00) — structured JSON GPIO control
  - Camera          (CA00) — snapshots, flash snapshots, settings, chunked JPEG
  - Microphone      (AA00) — WAV clip recording, settings, chunked audio
  - Speaker         (AB00) — WAV clip upload, playback, async status
  - Config          (CF00) — extensible typed NVS configuration

Protocol:
    Service UUIDs:
      Hardware HC00: 0000AC00-0000-1000-8000-00805F9B34FB
      Camera   CA00: 0000CA00-0000-1000-8000-00805F9B34FB
      Microphone AA00: 0000AA00-0000-1000-8000-00805F9B34FB
      Speaker  AB00: 0000AB00-0000-1000-8000-00805F9B34FB
      Config   CF00: 0000CF00-0000-1000-8000-00805F9B34FB

    HardwareControl characteristics:
      AC01 Write  — JSON command
      AC02 Notify — JSON response and events
      AC03 Read   — JSON capabilities

    Camera characteristics:
      CA01 Write  — "snapshot", "flash_snapshot", "flash_on", "flash_off"
      CA02 Write+Read — settings string
      CA03 Notify — chunked JPEG (chunk_size-byte chunks, 4-byte LE header; auto-sized from negotiated MTU)
      CA04 Read   — frame info JSON
      CA05 Read   — settings params schema

    Microphone characteristics:
      AA01 Write  — "record", "record:<ms>", "stop"
      AA02 Write+Read — settings string
      AA03 Notify — chunked WAV (4-byte LE header; auto-sized from MTU)
      AA04 Read   — recording info JSON
      AA05 Read   — settings params schema

    Speaker characteristics:
      AB01 Write  — "play", "stop", "clear"
      AB02 Write+Read — settings string (volume)
      AB03 Write  — chunked WAV upload (4-byte LE total size on first write)
      AB04 Read+Notify — status/event JSON
      AB05 Read   — settings params schema

    Config characteristics:
      CF01 Write  — "key=val,key=val,..."
      CF02 Read   — full state string
      CF03 Read   — schema string
"""

from __future__ import annotations

import asyncio
import json
import math
import struct
import time
import wave
from collections import deque
from dataclasses import dataclass, field
from typing import Any

try:
    from bleak import BleakScanner, BleakClient
except ImportError:
    BleakScanner = None
    BleakClient = None

# ── Service UUIDs ──────────────────────────────────────────────────────────

HARDWARE_SERVICE_UUID   = "0000ac00-0000-1000-8000-00805f9b34fb"
CAMERA_SERVICE_UUID     = "0000ca00-0000-1000-8000-00805f9b34fb"
MICROPHONE_SERVICE_UUID = "0000aa00-0000-1000-8000-00805f9b34fb"
SPEAKER_SERVICE_UUID    = "0000ab00-0000-1000-8000-00805f9b34fb"
CONFIG_SERVICE_UUID     = "0000cf00-0000-1000-8000-00805f9b34fb"

# HardwareControl
HC_COMMAND_CHAR      = "0000ac01-0000-1000-8000-00805f9b34fb"
HC_RESPONSE_CHAR     = "0000ac02-0000-1000-8000-00805f9b34fb"
HC_CAPABILITIES_CHAR = "0000ac03-0000-1000-8000-00805f9b34fb"

# Camera
CA_CONTROL_CHAR   = "0000ca01-0000-1000-8000-00805f9b34fb"
CA_SETTINGS_CHAR  = "0000ca02-0000-1000-8000-00805f9b34fb"
CA_FRAME_CHAR     = "0000ca03-0000-1000-8000-00805f9b34fb"
CA_INFO_CHAR      = "0000ca04-0000-1000-8000-00805f9b34fb"
CA_PARAMS_CHAR    = "0000ca05-0000-1000-8000-00805f9b34fb"

# Camera commands
CA_CMD_SNAPSHOT       = b"snapshot"
CA_CMD_FLASH_SNAPSHOT = b"flash_snapshot"

# Microphone
MC_CONTROL_CHAR  = "0000aa01-0000-1000-8000-00805f9b34fb"
MC_SETTINGS_CHAR = "0000aa02-0000-1000-8000-00805f9b34fb"
MC_AUDIO_CHAR    = "0000aa03-0000-1000-8000-00805f9b34fb"
MC_INFO_CHAR     = "0000aa04-0000-1000-8000-00805f9b34fb"
MC_PARAMS_CHAR   = "0000aa05-0000-1000-8000-00805f9b34fb"

# Microphone commands
MC_CMD_RECORD = b"record"
MC_CMD_STOP   = b"stop"

# Speaker
SP_CONTROL_CHAR  = "0000ab01-0000-1000-8000-00805f9b34fb"
SP_SETTINGS_CHAR = "0000ab02-0000-1000-8000-00805f9b34fb"
SP_AUDIO_CHAR    = "0000ab03-0000-1000-8000-00805f9b34fb"
SP_STATUS_CHAR   = "0000ab04-0000-1000-8000-00805f9b34fb"
SP_PARAMS_CHAR   = "0000ab05-0000-1000-8000-00805f9b34fb"

SP_CMD_PLAY  = b"play"
SP_CMD_STOP  = b"stop"
SP_CMD_CLEAR = b"clear"

SP_MAX_WAV_BYTES = 2_000_000

# Config
CF_CONTROL_CHAR   = "0000cf01-0000-1000-8000-00805f9b34fb"
CF_STATE_CHAR     = "0000cf02-0000-1000-8000-00805f9b34fb"
CF_SCHEMA_CHAR    = "0000cf03-0000-1000-8000-00805f9b34fb"


@dataclass
class CommandResult:
    """Result of a HardwareControl command."""

    ok: bool
    error: str = ""
    value: int | None = None
    raw: dict[str, Any] = field(default_factory=dict)


@dataclass
class Capabilities:
    """Capabilities reported by the HardwareControl service."""

    protocol: int = 0
    firmware: str = ""
    ops: set[str] = field(default_factory=set)


class GpioController:
    """Typed GPIO facade over the HardwareControl service."""

    def __init__(self, client: "ApiBleClient"):
        self._client = client

    async def set(self, pin: int, value: int) -> CommandResult:
        return await self._client.execute("gpio.set", pin=pin, value=value)

    async def get(self, pin: int) -> CommandResult:
        return await self._client.execute("gpio.get", pin=pin)

    async def set_mode(self, pin: int, mode: str) -> CommandResult:
        return await self._client.execute("gpio.set_mode", pin=pin, mode=mode)

    async def state(self) -> CommandResult:
        return await self._client.execute("gpio.state")

    async def set_timed(
        self,
        pin: int,
        value: int,
        duration_sec: float,
        final_value: int,
    ) -> CommandResult:
        if not math.isfinite(duration_sec) or duration_sec <= 0:
            return CommandResult(False, "duration_sec must be positive")
        duration_ms = max(1, round(duration_sec * 1000))
        if duration_ms > 0xFFFFFFFF:
            return CommandResult(False, "duration_sec is too large")
        return await self._client.execute(
            "gpio.set_timed",
            pin=pin,
            value=value,
            duration_ms=duration_ms,
            final_value=final_value,
        )


class ApiBleClient:
    """Unified BLE client for ApiBLE firmware (HardwareControl + Camera + Microphone + Speaker + Config)."""

    def __init__(self, device_name="ApiBLE", timeout=10.0, chunk_timeout=5.0):
        self._device_name = device_name
        self._timeout = timeout
        self._chunk_timeout = chunk_timeout
        self._client = None
        self._device = None
        self._frame_chunks = []
        self._frame_total = 0
        self._frame_event = None

        self._audio_chunks = []
        self._audio_total = 0
        self._audio_event = None
        self._mic_available = False

        self._speaker_available = False
        self._speaker_status: dict[str, Any] = {}
        self._speaker_waiter: asyncio.Future | None = None
        self._speaker_wait_events: set[str] = set()

        self._hc_available = False
        self._hc_mtu = 0
        self._hc_next_id = 1
        self._hc_pending: dict[int, asyncio.Future] = {}
        self._hc_events: deque[dict[str, Any]] = deque(maxlen=64)
        self.capabilities: Capabilities | None = None

        self.gpio = GpioController(self)

    # ── Connection ──────────────────────────────────────────────

    @property
    def is_connected(self) -> bool:
        """Whether the underlying Bleak client is connected."""
        return bool(
            self._client is not None
            and getattr(self._client, "is_connected", False)
        )

    async def connect(self, name=None):
        """Scan for the BLE device and connect."""
        if self.is_connected:
            return True

        if BleakScanner is None:
            raise RuntimeError("Bleak is required: pip install bleak")

        search_name = name or self._device_name
        print(f"Scanning for '{search_name}' (timeout {self._timeout}s)...")

        self._device = None

        def callback(d, adv_data):
            nonlocal self
            advertised = getattr(adv_data, "local_name", None) or ""
            if (d.name and search_name in d.name) or (advertised and search_name in advertised):
                self._device = d

        async with BleakScanner(callback) as scanner:
            start = time.monotonic()
            while self._device is None and (time.monotonic() - start) < self._timeout:
                await asyncio.sleep(0.2)

        if self._device is None:
            raise RuntimeError(f"Device '{search_name}' not found. Is it powered and advertising?")

        print(f"Found: {self._device.name} ({self._device.address})")

        self._client = BleakClient(self._device.address)
        await self._client.connect()

        if not self._client.is_connected:
            raise RuntimeError("Failed to connect")

        # Subscribe to camera frame notifications
        self._frame_event = asyncio.Event()
        await self._client.start_notify(CA_FRAME_CHAR, self._on_frame_notify)

        # Subscribe to microphone audio notifications
        self._audio_event = asyncio.Event()
        try:
            await self._client.start_notify(MC_AUDIO_CHAR, self._on_audio_notify)
            self._mic_available = True
        except Exception as exc:
            self._mic_available = False
            print(f"Microphone unavailable: {exc}")

        # Subscribe to speaker status notifications
        self._speaker_status = {}
        self._speaker_waiter = None
        self._speaker_wait_events.clear()
        try:
            await self._client.start_notify(
                SP_STATUS_CHAR, self._on_speaker_notify
            )
            self._speaker_available = True
        except Exception as exc:
            self._speaker_available = False
            print(f"Speaker unavailable: {exc}")

        self._hc_mtu = getattr(self._client, "mtu_size", 0) or 0
        self._hc_pending.clear()
        self._hc_events.clear()

        try:
            await self._client.start_notify(
                HC_RESPONSE_CHAR, self._on_hc_notify
            )
            self._hc_available = True
        except Exception as exc:
            self._hc_available = False
            print(f"HardwareControl unavailable: {exc}")

        if self._hc_available:
            await self._load_capabilities()

        if self._speaker_available:
            try:
                await self.get_speaker_status()
            except Exception:
                pass

        try:
            mtu = getattr(self._client, "mtu_size", 0) or 0
            print(f"Connected: {self._client.is_connected} (ATT MTU: {mtu})")
        except Exception:
            print(f"Connected: {self._client.is_connected}")
        return True

    async def _load_capabilities(self) -> None:
        """Read HC03 capabilities from the device."""
        try:
            raw = await self._client.read_gatt_char(HC_CAPABILITIES_CHAR)
            data = json.loads(bytes(raw).decode())
            self.capabilities = Capabilities(
                protocol=int(data.get("protocol", 0)),
                firmware=str(data.get("firmware", "")),
                ops=set(data.get("ops", [])),
            )
        except Exception as exc:
            self.capabilities = None
            self._hc_available = False
            print(f"HardwareControl capabilities unavailable: {exc}")

    async def disconnect(self):
        """Disconnect from the BLE device and clear connection state."""
        client = self._client
        if client is not None:
            if getattr(client, "is_connected", False):
                for char in (
                    CA_FRAME_CHAR,
                    MC_AUDIO_CHAR,
                    SP_STATUS_CHAR,
                    HC_RESPONSE_CHAR,
                ):
                    try:
                        await client.stop_notify(char)
                    except Exception:
                        pass
                await client.disconnect()
                print("Disconnected.")
            self._client = None

        for future in self._hc_pending.values():
            if not future.done():
                future.set_exception(RuntimeError("BLE disconnected"))
        self._hc_pending.clear()

        waiter = self._speaker_waiter
        if waiter is not None and not waiter.done():
            waiter.set_exception(
                RuntimeError(
                    "BLE disconnected; playback may continue on the device. "
                    "Reconnect and use get_speaker_status()/wait_for_speaker()."
                )
            )
        self._speaker_waiter = None
        self._speaker_wait_events.clear()

        self._hc_available = False
        self._mic_available = False
        self._speaker_available = False
        self.capabilities = None

    # ── Camera: Frame chunk reception ───────────────────────────

    def _on_frame_notify(self, sender, data):
        """Reassemble chunked JPEG frames from BLE notifications."""
        if self._frame_total == 0:
            if len(data) < 4:
                return
            self._frame_total = struct.unpack("<I", data[:4])[0]
            self._frame_chunks = [data[4:]]
        else:
            self._frame_chunks.append(data)

        total = sum(len(c) for c in self._frame_chunks)
        if total >= self._frame_total:
            self._frame_event.set()

    def _on_audio_notify(self, sender, data):
        """Reassemble chunked WAV clips from BLE notifications."""
        if self._audio_total == 0:
            if len(data) < 4:
                return
            self._audio_total = struct.unpack("<I", data[:4])[0]
            self._audio_chunks = [data[4:]]
        else:
            self._audio_chunks.append(data)

        total = sum(len(c) for c in self._audio_chunks)
        if total >= self._audio_total and self._audio_event is not None:
            self._audio_event.set()

    def _on_speaker_notify(self, sender, data):
        """Handle AB04 status and completion events."""
        try:
            payload = json.loads(bytes(data).decode())
        except Exception as exc:
            print(f"Speaker: invalid notification: {exc}")
            return

        self._speaker_status = payload
        event = payload.get("event")
        waiter = self._speaker_waiter
        if (
            waiter is not None
            and not waiter.done()
            and event in self._speaker_wait_events
        ):
            waiter.set_result(payload)

    async def _request_frame(self, command: bytes) -> bytes:
        """Send one camera command and return the assembled JPEG."""
        self._frame_total = 0
        self._frame_chunks = []
        self._frame_event.clear()

        await self._client.write_gatt_char(CA_CONTROL_CHAR, command, response=True)

        try:
            await asyncio.wait_for(self._frame_event.wait(), timeout=self._chunk_timeout)
        except asyncio.TimeoutError:
            name = command.decode(errors="replace")
            raise RuntimeError(f"Timed out waiting for frame chunks after '{name}'")

        return b"".join(self._frame_chunks)

    def _save_frame(self, output_path: str, data: bytes) -> None:
        """Write one JPEG frame to disk."""
        with open(output_path, "wb") as f:
            f.write(data)

    async def _read_frame_info(self) -> dict:
        """Read CA04 frame metadata."""
        try:
            raw = await self._client.read_gatt_char(CA_INFO_CHAR)
            info = json.loads(bytes(raw).decode())
            print(f"  Info: {info.get('w', '?')}x{info.get('h', '?')}, quality={info.get('q', '?')}")
            return info
        except Exception:
            return {}

    # ── Camera: Capture ───────────────────────────────────────

    async def capture(self, output_path="snapshot.jpg"):
        """Take a normal photo and save it to disk."""
        data = await self._request_frame(CA_CMD_SNAPSHOT)
        self._save_frame(output_path, data)
        print(f"Frame saved: {output_path} ({len(data)} bytes)")
        return await self._read_frame_info()

    async def capture_with_flash(self, output_path="snapshot.jpg"):
        """Take one photo using the firmware's atomic flash-snapshot command."""
        data = await self._request_frame(CA_CMD_FLASH_SNAPSHOT)
        self._save_frame(output_path, data)
        print(f"Flash frame saved: {output_path} ({len(data)} bytes)")
        return await self._read_frame_info()

    async def flash_capture(self, output_path="snapshot.jpg"):
        """Compatibility alias for :meth:`capture_with_flash`."""
        return await self.capture_with_flash(output_path)

    async def stream(self, count=5, delay_sec=1.0, output_pattern="snapshot_{:02d}.jpg"):
        """Capture multiple consecutive photos."""
        results = []
        for i in range(count):
            print(f"\nCapture {i+1}/{count}:")
            path = output_pattern.format(i + 1)
            info = await self.capture(path)
            results.append(info)
            if i < count - 1:
                await asyncio.sleep(delay_sec)
        return results

    # ── Camera: Settings ──────────────────────────────────────

    async def get_camera_settings(self) -> dict:
        """Read current camera settings."""
        try:
            raw = await self._client.read_gatt_char(CA_SETTINGS_CHAR)
            text = bytes(raw).decode()
            settings = {}
            for pair in text.split(","):
                if "=" in pair:
                    k, v = pair.split("=", 1)
                    settings[k.strip()] = v.strip()
            return settings
        except Exception as e:
            print(f"Error reading settings: {e}")
            return {}

    async def set_camera_settings(self, **settings):
        """Update camera settings."""
        payload = ",".join(f"{k}={v}" for k, v in settings.items())
        await self._client.write_gatt_char(
            CA_SETTINGS_CHAR, payload.encode(), response=True
        )
        print(f"Camera settings sent: {payload}")

    async def get_camera_params(self) -> dict:
        """Get valid camera setting keys, types, and ranges."""
        try:
            raw = await self._client.read_gatt_char(CA_PARAMS_CHAR)
            return json.loads(bytes(raw).decode())
        except Exception as e:
            print(f"Error reading params: {e}")
            return {}

    # ── Microphone: Recording ──────────────────────────────────

    async def record_audio(
        self,
        output_path="recording.wav",
        duration_ms=None,
        timeout=None,
    ):
        """Record a WAV clip and save it to disk."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._mic_available:
            raise RuntimeError(
                "Microphone service unavailable; reflash ApiBLE firmware."
            )
        if duration_ms is not None and duration_ms <= 0:
            raise ValueError("duration_ms must be positive")

        if duration_ms is None:
            command = MC_CMD_RECORD
            settings = await self.get_microphone_settings()
            try:
                expected_sec = max(
                    1.0, int(settings.get("duration_ms", 3000)) / 1000.0
                )
            except (TypeError, ValueError):
                expected_sec = 3.0
        else:
            command = f"record:{int(duration_ms)}".encode()
            expected_sec = duration_ms / 1000.0

        self._audio_total = 0
        self._audio_chunks = []
        if self._audio_event is not None:
            self._audio_event.clear()

        await self._client.write_gatt_char(
            MC_CONTROL_CHAR, command, response=True
        )

        if timeout is None:
            timeout = max(self._chunk_timeout, expected_sec * 4.0 + 15.0)

        try:
            await asyncio.wait_for(self._audio_event.wait(), timeout=timeout)
        except asyncio.TimeoutError:
            name = command.decode(errors="replace")
            raise RuntimeError(f"Timed out waiting for audio after '{name}'")

        data = b"".join(self._audio_chunks)[: self._audio_total]
        self._save_frame(output_path, data)
        print(f"Audio saved: {output_path} ({len(data)} bytes)")
        return await self.get_microphone_info()

    async def stop_recording(self):
        """Stop an in-progress recording; captured audio is still sent."""
        if not self._mic_available:
            raise RuntimeError(
                "Microphone service unavailable; reflash ApiBLE firmware."
            )
        await self._client.write_gatt_char(
            MC_CONTROL_CHAR, MC_CMD_STOP, response=True
        )

    # ── Microphone: Settings ───────────────────────────────────

    async def get_microphone_settings(self) -> dict:
        """Read current microphone settings."""
        try:
            raw = await self._client.read_gatt_char(MC_SETTINGS_CHAR)
            text = bytes(raw).decode()
            settings = {}
            for pair in text.split(","):
                if "=" in pair:
                    k, v = pair.split("=", 1)
                    settings[k.strip()] = v.strip()
            return settings
        except Exception as e:
            print(f"Error reading microphone settings: {e}")
            return {}

    async def set_microphone_settings(self, **settings):
        """Update microphone settings."""
        payload = ",".join(f"{k}={v}" for k, v in settings.items())
        await self._client.write_gatt_char(
            MC_SETTINGS_CHAR, payload.encode(), response=True
        )
        print(f"Microphone settings sent: {payload}")

    async def get_microphone_params(self) -> dict:
        """Get valid microphone setting keys, types, and ranges."""
        try:
            raw = await self._client.read_gatt_char(MC_PARAMS_CHAR)
            return json.loads(bytes(raw).decode())
        except Exception as e:
            print(f"Error reading microphone params: {e}")
            return {}

    async def get_microphone_info(self) -> dict:
        """Read AA04 recording metadata."""
        try:
            raw = await self._client.read_gatt_char(MC_INFO_CHAR)
            return json.loads(bytes(raw).decode())
        except Exception as e:
            print(f"Error reading microphone info: {e}")
            return {}

    # ── Speaker: Status/events ─────────────────────────────────

    def _arm_speaker_waiter(self, events):
        if self._speaker_waiter is not None and not self._speaker_waiter.done():
            self._speaker_waiter.cancel()
        loop = asyncio.get_running_loop()
        self._speaker_waiter = loop.create_future()
        self._speaker_wait_events = set(events)
        return self._speaker_waiter

    def _clear_speaker_waiter(self):
        self._speaker_waiter = None
        self._speaker_wait_events = set()

    async def _await_speaker_event(self, future, timeout):
        try:
            return await asyncio.wait_for(future, timeout)
        except asyncio.TimeoutError:
            raise RuntimeError("Timed out waiting for speaker event")
        finally:
            self._clear_speaker_waiter()

    async def get_speaker_status(self) -> dict:
        """Read the current AB04 status JSON."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )
        try:
            raw = await self._client.read_gatt_char(SP_STATUS_CHAR)
            payload = json.loads(bytes(raw).decode())
            self._speaker_status = payload
            return payload
        except Exception as exc:
            raise RuntimeError(f"Failed to read speaker status: {exc}")

    async def get_speaker_settings(self) -> dict:
        """Read speaker settings."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )
        try:
            raw = await self._client.read_gatt_char(SP_SETTINGS_CHAR)
            text = bytes(raw).decode()
            settings = {}
            for pair in text.split(","):
                if "=" in pair:
                    k, v = pair.split("=", 1)
                    settings[k.strip()] = v.strip()
            return settings
        except Exception as exc:
            raise RuntimeError(f"Failed to read speaker settings: {exc}")

    async def set_speaker_settings(self, **settings):
        """Update speaker settings."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )
        payload = ",".join(f"{k}={v}" for k, v in settings.items())
        await self._client.write_gatt_char(
            SP_SETTINGS_CHAR, payload.encode(), response=True
        )
        print(f"Speaker settings sent: {payload}")

    async def get_speaker_params(self) -> dict:
        """Read valid speaker setting keys and ranges."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )
        try:
            raw = await self._client.read_gatt_char(SP_PARAMS_CHAR)
            return json.loads(bytes(raw).decode())
        except Exception as exc:
            raise RuntimeError(f"Failed to read speaker params: {exc}")

    # ── Speaker: Upload/play ───────────────────────────────────

    async def upload_speaker_wav(
        self,
        path,
        progress=True,
        timeout=180.0,
    ) -> dict:
        """Upload a PCM WAV file to the speaker buffer."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )

        try:
            with wave.open(path, "rb") as wav:
                comptype = wav.getcomptype()
                channels = wav.getnchannels()
                sampwidth = wav.getsampwidth()
                rate = wav.getframerate()
        except Exception as exc:
            raise RuntimeError(f"Could not read WAV '{path}': {exc}")

        if (
            comptype != "NONE"
            or sampwidth != 2
            or channels not in (1, 2)
            or not (8000 <= rate <= 48000)
        ):
            raise RuntimeError(
                "Unsupported WAV: need PCM 16-bit mono/stereo, 8-48 kHz. "
                "Convert with: ffmpeg -i in.wav -ar 16000 -ac 1 "
                "-sample_fmt s16 out.wav"
            )

        try:
            with open(path, "rb") as f:
                data = f.read()
        except OSError as exc:
            raise RuntimeError(f"Could not read '{path}': {exc}")

        if len(data) < 44:
            raise RuntimeError("WAV file is too small")
        if len(data) > SP_MAX_WAV_BYTES:
            raise RuntimeError(
                f"WAV is too large ({len(data)} bytes); max is "
                f"{SP_MAX_WAV_BYTES} bytes"
            )

        status = await self.get_speaker_status()
        if status.get("state") in ("playing", "uploading"):
            raise RuntimeError(
                f"Speaker is {status.get('state')}; wait or stop it first"
            )

        waiter = self._arm_speaker_waiter({"upload_done", "upload_error"})

        mtu = getattr(self._client, "mtu_size", 0) or 23
        chunk = max(20, min(512, int(mtu) - 3))
        first_payload = max(1, chunk - 4)

        try:
            first = struct.pack("<I", len(data)) + data[:first_payload]
            await self._client.write_gatt_char(
                SP_AUDIO_CHAR, first, response=True
            )

            offset = first_payload
            report_step = max(1, len(data) // 10)
            next_report = report_step
            while offset < len(data):
                part = data[offset : offset + chunk]
                await self._client.write_gatt_char(
                    SP_AUDIO_CHAR, part, response=True
                )
                offset += len(part)
                if progress and offset >= next_report:
                    print(
                        f"\r  Upload {offset}/{len(data)} bytes",
                        end="",
                        flush=True,
                    )
                    next_report += report_step
            if progress:
                print()

            event = await self._await_speaker_event(waiter, timeout)
        except RuntimeError:
            self._clear_speaker_waiter()
            raise
        except Exception as exc:
            self._clear_speaker_waiter()
            raise RuntimeError(f"Speaker upload failed: {exc}")

        if event.get("event") == "upload_error" or event.get("state") == "error":
            raise RuntimeError(str(event.get("error", "upload_failed")))
        return event

    async def play_speaker(self, wait=True, timeout=None) -> dict:
        """Play the uploaded clip."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )

        if not wait:
            status = await self.get_speaker_status()
            state = status.get("state")
            if state == "playing":
                return status
            if state != "ready":
                raise RuntimeError(
                    f"Speaker has no playable clip (state={state})"
                )
            await self._client.write_gatt_char(
                SP_CONTROL_CHAR, SP_CMD_PLAY, response=True
            )
            result = dict(status)
            result["state"] = "playing"
            return result

        waiter = self._arm_speaker_waiter({"play_done", "stopped", "error"})
        try:
            status = await self.get_speaker_status()

            if waiter.done():
                event = await self._await_speaker_event(waiter, 1.0)
            else:
                state = status.get("state")
                if state == "playing":
                    pass
                elif state == "ready":
                    await self._client.write_gatt_char(
                        SP_CONTROL_CHAR, SP_CMD_PLAY, response=True
                    )
                else:
                    raise RuntimeError(
                        f"Speaker has no playable clip (state={state})"
                    )

                if timeout is None:
                    timeout = (
                        float(status.get("duration_ms", 0)) / 1000.0 + 15.0
                    )
                event = await self._await_speaker_event(waiter, timeout)
        except Exception:
            self._clear_speaker_waiter()
            raise

        if event.get("event") == "error" or event.get("state") == "error":
            raise RuntimeError(str(event.get("error", "playback_failed")))
        return event

    async def play_speaker_wav(self, path, wait=True, progress=True) -> dict:
        """Upload and play a WAV file."""
        await self.upload_speaker_wav(path, progress=progress)
        return await self.play_speaker(wait=wait)

    async def stop_speaker(self):
        """Stop playback. The device may continue if the BLE link drops."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )
        await self._client.write_gatt_char(
            SP_CONTROL_CHAR, SP_CMD_STOP, response=True
        )

    async def clear_speaker(self):
        """Free the uploaded speaker clip."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )
        await self._client.write_gatt_char(
            SP_CONTROL_CHAR, SP_CMD_CLEAR, response=True
        )

    async def wait_for_speaker(self, timeout=None) -> dict:
        """Wait for the current playback to finish or fail."""
        if not self.is_connected:
            raise RuntimeError("Not connected")
        if not self._speaker_available:
            raise RuntimeError(
                "Speaker service unavailable; reflash ApiBLE firmware."
            )

        waiter = self._arm_speaker_waiter({"play_done", "stopped", "error"})
        try:
            status = await self.get_speaker_status()

            if waiter.done():
                event = await self._await_speaker_event(waiter, 1.0)
            else:
                state = status.get("state")
                if state == "playing":
                    if timeout is None:
                        timeout = (
                            float(status.get("duration_ms", 0)) / 1000.0
                            + 15.0
                        )
                    event = await self._await_speaker_event(waiter, timeout)
                elif state == "ready":
                    self._clear_speaker_waiter()
                    return status
                elif state == "error":
                    self._clear_speaker_waiter()
                    raise RuntimeError(
                        str(status.get("error", "speaker_error"))
                    )
                elif state == "uploading":
                    self._clear_speaker_waiter()
                    raise RuntimeError("Speaker upload is still in progress")
                else:
                    self._clear_speaker_waiter()
                    return status
        except Exception:
            self._clear_speaker_waiter()
            raise

        if event.get("event") == "error" or event.get("state") == "error":
            raise RuntimeError(str(event.get("error", "playback_failed")))
        return event

    # ── HardwareControl ────────────────────────────────────────

    def _on_hc_notify(self, sender, data):
        """Handle HC02 responses and async events."""
        try:
            payload = json.loads(bytes(data).decode())
        except Exception as exc:
            print(f"HardwareControl: invalid notification: {exc}")
            return

        if "event" in payload:
            self._hc_events.append(payload)
            return

        request_id = payload.get("id")
        if not isinstance(request_id, int):
            return
        future = self._hc_pending.pop(request_id, None)
        if future and not future.done():
            future.set_result(payload)

    async def execute(self, op: str, **args: Any) -> CommandResult:
        """Send one HardwareControl JSON command and await its response."""
        if not self._hc_available:
            return CommandResult(
                False,
                "HardwareControl service unavailable; reflash ApiBLE firmware.",
            )
        if self.capabilities is not None and op not in self.capabilities.ops:
            return CommandResult(
                False,
                f"Firmware does not support '{op}'; reflash ApiBLE firmware.",
            )

        request_id = self._hc_next_id
        self._hc_next_id = (self._hc_next_id + 1) & 0xFFFFFFFF
        if self._hc_next_id == 0:
            self._hc_next_id = 1

        payload = {"id": request_id, "op": op, **args}
        encoded = json.dumps(payload, separators=(",", ":")).encode()
        if self._hc_mtu and len(encoded) + 3 > self._hc_mtu:
            return CommandResult(
                False,
                f"BLE MTU too small for command "
                f"({len(encoded) + 3} > {self._hc_mtu}).",
            )

        loop = asyncio.get_running_loop()
        future = loop.create_future()
        self._hc_pending[request_id] = future

        try:
            await self._client.write_gatt_char(
                HC_COMMAND_CHAR, encoded, response=True
            )
            response = await asyncio.wait_for(
                future, timeout=self._chunk_timeout
            )
        except asyncio.TimeoutError:
            self._hc_pending.pop(request_id, None)
            return CommandResult(
                False, "Timed out waiting for HardwareControl response."
            )
        except Exception as exc:
            self._hc_pending.pop(request_id, None)
            return CommandResult(
                False, f"HardwareControl request failed: {exc}"
            )

        if not response.get("ok", False):
            return CommandResult(
                False,
                str(response.get("error", "unknown_error")),
                raw=response,
            )
        return CommandResult(
            True,
            value=response.get("value"),
            raw=response,
        )

    def drain_events(self) -> list[dict[str, Any]]:
        """Return and clear pending HC02 events."""
        events = list(self._hc_events)
        self._hc_events.clear()
        return events

    # ── Config ──────────────────────────────────────────────────

    async def get_config(self) -> dict:
        """Read full config state."""
        try:
            raw = await self._client.read_gatt_char(CF_STATE_CHAR)
            text = bytes(raw).decode()
            config = {}
            for pair in text.split(","):
                if "=" in pair:
                    k, v = pair.split("=", 1)
                    config[k.strip()] = v.strip()
            return config
        except Exception as e:
            print(f"Error reading config: {e}")
            return {}

    async def set_config(self, **kwargs):
        """Set one or more config keys."""
        payload = ",".join(f"{k}={v}" for k, v in kwargs.items())
        await self._client.write_gatt_char(
            CF_CONTROL_CHAR, payload.encode(), response=True
        )
        print(f"Config sent: {payload}")

    async def get_config_schema(self) -> str:
        """Read config schema (key:type:default)."""
        try:
            raw = await self._client.read_gatt_char(CF_SCHEMA_CHAR)
            return bytes(raw).decode()
        except Exception as e:
            print(f"Error reading schema: {e}")
            return ""

    async def reset_config(self):
        """Clear all config keys."""
        await self._client.write_gatt_char(
            CF_CONTROL_CHAR, b"__clear", response=True
        )
        print("Config cleared.")
