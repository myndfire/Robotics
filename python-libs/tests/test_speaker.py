"""Tests for the AB00 Speaker client."""

from __future__ import annotations

import asyncio
import json
import os
import struct
import tempfile
import unittest
import wave

from embedded_system_services.api_ble.client import (
    SP_AUDIO_CHAR,
    SP_CONTROL_CHAR,
    SP_PARAMS_CHAR,
    SP_SETTINGS_CHAR,
    SP_STATUS_CHAR,
    ApiBleClient,
)


class FakeSpeakerBle:
    def __init__(self, client: ApiBleClient):
        self.client = client
        self.is_connected = True
        self.mtu_size = 247
        self.status = {"state": "ready", "duration_ms": 10}
        self.settings = "volume=70"
        self.upload_error = False
        self.upload_total = None
        self.upload_received = 0
        self.audio_payload = bytearray()
        self.first_header = None
        self.control_writes: list[bytes] = []

    async def write_gatt_char(self, char, data, response=True):
        if char == SP_AUDIO_CHAR:
            data = bytes(data)
            if self.upload_total is None:
                self.upload_total = struct.unpack("<I", data[:4])[0]
                self.first_header = data[:4]
                payload = data[4:]
            else:
                payload = data
            self.audio_payload.extend(payload)
            self.upload_received += len(payload)
            if self.upload_received >= self.upload_total:
                if self.upload_error:
                    event = {
                        "state": "error",
                        "event": "upload_error",
                        "error": "unsupported_wav",
                    }
                else:
                    event = {
                        "state": "ready",
                        "event": "upload_done",
                        "size": self.upload_total,
                    }
                self.client._on_speaker_notify(
                    None, json.dumps(event).encode()
                )
        elif char == SP_CONTROL_CHAR:
            self.control_writes.append(bytes(data))
            if data == b"play":
                self.client._on_speaker_notify(
                    None,
                    json.dumps(
                        {"state": "playing", "event": "play_started"}
                    ).encode(),
                )
                self.client._on_speaker_notify(
                    None,
                    json.dumps(
                        {"state": "ready", "event": "play_done",
                         "duration_ms": 10}
                    ).encode(),
                )
            elif data == b"stop":
                self.client._on_speaker_notify(
                    None,
                    json.dumps(
                        {"state": "ready", "event": "stopped"}
                    ).encode(),
                )
            elif data == b"clear":
                self.client._on_speaker_notify(
                    None,
                    json.dumps(
                        {"state": "empty", "event": "cleared"}
                    ).encode(),
                )
        elif char == SP_SETTINGS_CHAR:
            self.settings = bytes(data).decode()

    async def read_gatt_char(self, char):
        if char == SP_STATUS_CHAR:
            return json.dumps(self.status).encode()
        if char == SP_SETTINGS_CHAR:
            return self.settings.encode()
        if char == SP_PARAMS_CHAR:
            return json.dumps(
                {"volume": {"min": 0, "max": 100, "def": 70}}
            ).encode()
        return b""


def make_client():
    client = ApiBleClient()
    client._speaker_available = True
    fake = FakeSpeakerBle(client)
    client._client = fake
    return client, fake


def make_wav(path, seconds=0.1, rate=16000):
    frames = int(rate * seconds)
    with wave.open(path, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(rate)
        wav.writeframes(b"\x00\x00" * frames)


class SpeakerTests(unittest.IsolatedAsyncioTestCase):
    async def test_upload_chunks_and_completion(self):
        client, fake = make_client()

        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "clip.wav")
            make_wav(path)
            with open(path, "rb") as f:
                original = f.read()

            event = await client.upload_speaker_wav(path, progress=False)

            self.assertEqual(event["event"], "upload_done")
            self.assertEqual(fake.first_header, struct.pack("<I", len(original)))
            self.assertEqual(bytes(fake.audio_payload), original)

    async def test_upload_error_is_raised(self):
        client, fake = make_client()
        fake.upload_error = True

        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "clip.wav")
            make_wav(path)
            with self.assertRaises(RuntimeError) as ctx:
                await client.upload_speaker_wav(path, progress=False)
            self.assertIn("unsupported_wav", str(ctx.exception))

    async def test_play_waits_for_completion(self):
        client, fake = make_client()

        event = await client.play_speaker()

        self.assertEqual(event["event"], "play_done")
        self.assertEqual(fake.control_writes, [b"play"])

    async def test_play_no_wait_returns_immediately(self):
        client, fake = make_client()

        result = await client.play_speaker(wait=False)

        self.assertEqual(result["state"], "playing")
        self.assertEqual(fake.control_writes, [b"play"])

    async def test_play_speaker_wav(self):
        client, fake = make_client()

        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "clip.wav")
            make_wav(path)
            event = await client.play_speaker_wav(
                path, progress=False, wait=True
            )

        self.assertEqual(event["event"], "play_done")
        self.assertEqual(fake.control_writes, [b"play"])

    async def test_wait_for_speaker_async_completion(self):
        client, fake = make_client()
        fake.status = {"state": "playing", "duration_ms": 10}

        def finish():
            client._on_speaker_notify(
                None,
                json.dumps(
                    {"state": "ready", "event": "play_done"}
                ).encode(),
            )

        asyncio.get_running_loop().call_later(0.01, finish)
        event = await client.wait_for_speaker(timeout=1.0)

        self.assertEqual(event["event"], "play_done")

    async def test_stop_and_clear(self):
        client, fake = make_client()

        await client.stop_speaker()
        await client.clear_speaker()

        self.assertEqual(fake.control_writes, [b"stop", b"clear"])

    async def test_settings(self):
        client, fake = make_client()

        await client.set_speaker_settings(volume=80)
        settings = await client.get_speaker_settings()
        params = await client.get_speaker_params()

        self.assertEqual(settings["volume"], "80")
        self.assertEqual(params["volume"]["max"], 100)

    async def test_requires_speaker_service(self):
        client = ApiBleClient()
        client._speaker_available = False

        with self.assertRaises(RuntimeError):
            await client.play_speaker()


if __name__ == "__main__":
    unittest.main()
