"""Tests for the AA00 Microphone client."""

from __future__ import annotations

import asyncio
import json
import os
import struct
import tempfile
import unittest

from embedded_system_services.api_ble.client import (
    MC_CONTROL_CHAR,
    MC_INFO_CHAR,
    ApiBleClient,
)


class FakeAudioBle:
    def __init__(self, client: ApiBleClient, wav: bytes):
        self.client = client
        self.wav = wav
        self.is_connected = True
        self.writes: list[tuple[str, bytes]] = []

    async def write_gatt_char(self, char, data, response=True):
        self.writes.append((char, bytes(data)))
        if char == MC_CONTROL_CHAR:
            self.client._on_audio_notify(
                None, struct.pack("<I", len(self.wav)) + self.wav[:10]
            )
            self.client._on_audio_notify(None, self.wav[10:])

    async def read_gatt_char(self, char):
        if char == MC_INFO_CHAR:
            return json.dumps({"size": len(self.wav), "rate": 16000}).encode()
        return b""


def make_client(wav: bytes):
    client = ApiBleClient()
    client._audio_event = asyncio.Event()
    client._mic_available = True
    fake = FakeAudioBle(client, wav)
    client._client = fake
    return client, fake


class MicrophoneTests(unittest.IsolatedAsyncioTestCase):
    async def test_record_audio_reassembles_and_saves_wav(self):
        wav = b"RIFF" + bytes(range(64))
        client, fake = make_client(wav)

        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "clip.wav")
            info = await client.record_audio(path, duration_ms=250)

            with open(path, "rb") as f:
                self.assertEqual(f.read(), wav)
            self.assertEqual(info["size"], len(wav))

        self.assertEqual(fake.writes[0][0], MC_CONTROL_CHAR)
        self.assertEqual(fake.writes[0][1], b"record:250")

    async def test_stop_recording_writes_stop(self):
        client, fake = make_client(b"RIFF")

        await client.stop_recording()

        self.assertEqual(fake.writes[0], (MC_CONTROL_CHAR, b"stop"))

    async def test_record_requires_microphone_service(self):
        client = ApiBleClient()
        client._mic_available = False

        with self.assertRaises(RuntimeError):
            await client.record_audio("clip.wav")


if __name__ == "__main__":
    unittest.main()
