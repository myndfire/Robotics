#!/usr/bin/env python3
"""CLI test tool for the unified ApiBLE firmware over BLE.

Communicates with an ESP32-S3 running ApiBLE — advertises as "ApiBLE",
delivers structured GPIO control, camera snapshots, microphone clips,
speaker playback, and extensible typed config via five BLE services
(HC00, CA00, AA00, AB00, CF00).

── Quick Start ───────────────────────────────────────────────────

    1. Install PlatformIO once (from the repo root):
       uv tool install platformio==6.1.19

    2. Flash the firmware (from the repo root):
       cd firmware/apps/ApiBLE && pio run --target upload

    3. Install host deps (from test/host):
       cd test/host && uv sync

    4. Run tests (from test/host):
       uv run python test_api_ble.py                       # single snapshot
       uv run python test_api_ble.py --stream 5 --delay 2  # 5 captures
       uv run python test_api_ble.py --camera-settings     # read settings
       uv run python test_api_ble.py --set-cam quality=10  # change setting
       uv run python test_api_ble.py --chunk-delay-ms 2    # tune BLE throughput
       uv run python test_api_ble.py --record test.wav     # record audio
       uv run python test_api_ble.py --record-ms 2000 --record test.wav
       uv run python test_api_ble.py --mic-settings        # read mic settings
       uv run python test_api_ble.py --set-mic gain_auto=1  # change mic setting
       uv run python test_api_ble.py --play-wav test.wav   # upload + play
       uv run python test_api_ble.py --play-wav test.wav --no-wait
     uv run python test_api_ble.py --pin 40:out          # configure GPIO
     uv run python test_api_ble.py --set-pin 40:1        # GPIO HIGH
     uv run python test_api_ble.py --get-pin 40          # read GPIO 40
     uv run python test_api_ble.py --gpio-timed 40:0:5000:1 --wait 6
     uv run python test_api_ble.py --config tenant_id=abc,user_id=xyz
       uv run python test_api_ble.py --show-config         # read all config
       uv run python test_api_ble.py --schema              # read config schema

     BLE throughput knobs (firmware, persisted in NVS "cam"):
        --chunk-delay-ms MS   delay between JPEG notify chunks (default 8)
        --chunk-size N        fixed chunk bytes; 0 = auto-size from MTU
        --ble-mtu N           local ATT MTU cap (23-517, default 517)

     Default BLE scan timeout is 3s (override with --timeout).

── BLE Protocol ───────────────────────────────────────────────────

    Camera  CA00:
      CA01 Write  — "snapshot", "flash_snapshot", "flash_on", "flash_off"
      CA02 Write+Read — settings string
      CA03 Notify — chunked JPEG (chunk_size-byte chunks, 4-byte LE header)
      CA04 Read   — frame info JSON
      CA05 Read   — params schema JSON

    Microphone AA00:
      AA01 Write  — "record", "record:<ms>", "stop"
      AA02 Write+Read — settings string
      AA03 Notify — chunked WAV (4-byte LE header)
      AA04 Read   — recording info JSON
      AA05 Read   — params schema JSON

    Speaker AB00:
      AB01 Write  — "play", "stop", "clear"
      AB02 Write+Read — settings string
      AB03 Write  — chunked WAV upload (4-byte LE total size first)
      AB04 Read+Notify — status/event JSON
      AB05 Read   — params schema JSON

    Hardware HC00:
      AC01 Write  — JSON command
      AC02 Notify — JSON response and gpio.final events
      AC03 Read   — JSON capabilities

      Example command:
        {"id":43,"op":"gpio.set_timed","pin":40,"value":0,
         "duration_ms":5000,"final_value":1}

    Config  CF00:
      CF01 Write  — "key=val,key=val,..."
      CF02 Read   — full state string
      CF03 Read   — schema string
"""

import asyncio
import argparse
import json
import sys

from embedded_system_services.api_ble import ApiBleClient


async def main():
    parser = argparse.ArgumentParser(
        description="Test tool for ApiBLE unified firmware via embedded_system_services"
    )
    parser.add_argument("--timeout", type=float, default=3.0,
                        help="BLE scan timeout in seconds (default: 3)")

    # Camera
    camera = parser.add_argument_group("Camera (CA00)")
    camera.add_argument("--snapshot", type=str, nargs="?", const="snapshot.jpg",
                        default=None, metavar="FILE",
                        help="Take a single snapshot (default: snapshot.jpg)")
    camera.add_argument("--stream", type=int, default=0, metavar="N",
                        help="Capture N consecutive snapshots")
    camera.add_argument("--delay", type=float, default=1.0, metavar="SEC",
                        help="Delay between stream captures (default: 1s)")
    camera.add_argument("--flash", action="store_true",
                        help="Take a photo using the atomic flash_snapshot command")
    camera.add_argument("--camera-settings", action="store_true",
                        help="Read camera settings")
    camera.add_argument("--set-cam", type=str, default=None, metavar="KEY=VAL,...",
                        help="Update camera settings (e.g., quality=10,vflip=0)")
    camera.add_argument("--chunk-delay-ms", type=int, default=None, metavar="MS",
                        help="Set BLE chunk delay (ms) between notify chunks (persisted)")
    camera.add_argument("--chunk-size", type=int, default=None, metavar="N",
                        help="Fixed chunk size in bytes; 0 = auto-size from MTU (persisted)")
    camera.add_argument("--ble-mtu", type=int, default=None, metavar="N",
                        help="Local ATT MTU cap (23-517, persisted)")
    camera.add_argument("--cam-params", action="store_true",
                        help="Read valid camera settings schema")

    # Microphone
    mic = parser.add_argument_group("Microphone (AA00)")
    mic.add_argument("--record", type=str, nargs="?", const="recording.wav",
                     default=None, metavar="FILE",
                     help="Record a WAV clip (default filename: recording.wav)")
    mic.add_argument("--record-ms", type=int, default=None, metavar="MS",
                     help="Recording duration for --record (default: firmware setting)")
    mic.add_argument("--stop-record", action="store_true",
                     help="Stop an in-progress recording")
    mic.add_argument("--mic-settings", action="store_true",
                     help="Read microphone settings")
    mic.add_argument("--set-mic", type=str, default=None, metavar="KEY=VAL,...",
                     help="Update microphone settings (e.g., sample_rate=16000,gain_auto=1)")
    mic.add_argument("--mic-params", action="store_true",
                     help="Read microphone settings schema")
    mic.add_argument("--mic-info", action="store_true",
                     help="Read last recording info")

    # Speaker
    speaker = parser.add_argument_group("Speaker (AB00)")
    speaker.add_argument("--play-wav", type=str, default=None, metavar="FILE",
                         help="Upload and play a WAV file")
    speaker.add_argument("--upload-wav", type=str, default=None, metavar="FILE",
                         help="Upload a WAV file without playing")
    speaker.add_argument("--play-speaker", action="store_true",
                         help="Play the already-uploaded clip")
    speaker.add_argument("--no-wait", action="store_true",
                         help="Return immediately after starting playback")
    speaker.add_argument("--stop-speaker", action="store_true",
                         help="Stop speaker playback")
    speaker.add_argument("--wait-speaker", action="store_true",
                         help="Wait for current playback to finish")
    speaker.add_argument("--clear-speaker", action="store_true",
                         help="Free the uploaded speaker clip")
    speaker.add_argument("--speaker-volume", type=int, default=None, metavar="N",
                         help="Set speaker volume (0-100)")
    speaker.add_argument("--speaker-settings", action="store_true",
                         help="Read speaker settings")
    speaker.add_argument("--set-speaker", type=str, default=None, metavar="KEY=VAL,...",
                         help="Update speaker settings (e.g., volume=80)")
    speaker.add_argument("--speaker-status", action="store_true",
                         help="Read speaker status")
    speaker.add_argument("--speaker-params", action="store_true",
                         help="Read speaker settings schema")

    # GPIO
    gpio = parser.add_argument_group("GPIO (HC00)")
    gpio.add_argument("--pin", type=str, default=None,
                      help='Configure pin mode. Format: "40:out"')
    gpio.add_argument("--set-pin", type=str, default=None,
                      help='Digital write. Format: "40:1" (HIGH) or "40:0" (LOW)')
    gpio.add_argument("--get-pin", type=str, default=None,
                      help='Read pin. Format: "40"')
    gpio.add_argument("--gpio-timed", type=str, default=None,
                      help='Timed set. Format: "40:0:5000:1" '
                           '(pin:value:duration_ms:final_value)')
    gpio.add_argument("--gpio-state", action="store_true",
                      help="Read full GPIO state")
    gpio.add_argument("--wait", type=float, default=0.0, metavar="SEC",
                      help="Keep the connection open after commands and print gpio.final events")

    # Config
    config = parser.add_argument_group("Config (CF00)")
    config.add_argument("--config", type=str, default=None, metavar="KEY=VAL,...",
                        help="Set config key(s). Example: tenant_id=abc,user_id=xyz")
    config.add_argument("--show-config", action="store_true",
                        help="Read all stored config keys")
    config.add_argument("--schema", action="store_true",
                        help="Read config schema (key:type:default)")
    config.add_argument("--clear-config", action="store_true",
                        help="Clear all config keys")

    args = parser.parse_args()

    # Default action: snapshot if nothing else specified
    if not any([
        args.snapshot is not None, args.stream > 0, args.flash,
        args.camera_settings, args.set_cam, args.cam_params, args.chunk_delay_ms is not None,
        args.chunk_size is not None, args.ble_mtu is not None,
        args.record is not None, args.record_ms is not None, args.stop_record,
        args.mic_settings, args.set_mic, args.mic_params, args.mic_info,
        args.play_wav, args.upload_wav, args.play_speaker,
        args.stop_speaker, args.wait_speaker, args.clear_speaker,
        args.speaker_volume is not None, args.speaker_settings,
        args.set_speaker, args.speaker_status, args.speaker_params,
        args.pin, args.set_pin, args.get_pin, args.gpio_timed,
        args.gpio_state, args.wait > 0,
        args.config, args.show_config, args.schema, args.clear_config
    ]):
        args.snapshot = "snapshot.jpg"

    client = ApiBleClient(timeout=args.timeout)

    try:
        await client.connect()

        # ── Camera ──────────────────────────────────────────────
        if args.chunk_delay_ms is not None:
            await client.set_camera_settings(chunk_delay_ms=args.chunk_delay_ms)
        if args.chunk_size is not None:
            await client.set_camera_settings(chunk_size=args.chunk_size)
        if args.ble_mtu is not None:
            await client.set_camera_settings(ble_mtu=args.ble_mtu)

        if args.set_cam:
            settings = {}
            for pair in args.set_cam.split(","):
                if "=" in pair:
                    k, v = pair.split("=", 1)
                    settings[k.strip()] = v.strip()
            await client.set_camera_settings(**settings)

        if args.camera_settings:
            settings = await client.get_camera_settings()
            print(json.dumps(settings, indent=2))

        if args.cam_params:
            params = await client.get_camera_params()
            print(json.dumps(params, indent=2))

        if args.flash:
            await client.capture_with_flash(args.snapshot or "snapshot_flash.jpg")
        elif args.stream > 0:
            await client.stream(count=args.stream, delay_sec=args.delay)
        elif args.snapshot:
            await client.capture(args.snapshot)

        # ── Microphone ──────────────────────────────────────────
        if args.set_mic:
            settings = {}
            for pair in args.set_mic.split(","):
                if "=" in pair:
                    k, v = pair.split("=", 1)
                    settings[k.strip()] = v.strip()
            await client.set_microphone_settings(**settings)

        if args.mic_settings:
            settings = await client.get_microphone_settings()
            print(json.dumps(settings, indent=2))

        if args.mic_params:
            params = await client.get_microphone_params()
            print(json.dumps(params, indent=2))

        if args.stop_record:
            await client.stop_recording()
            print("Stop requested")

        if args.record or args.record_ms is not None:
            info = await client.record_audio(
                args.record or "recording.wav",
                duration_ms=args.record_ms,
            )
            print(json.dumps(info, indent=2))

        if args.mic_info:
            info = await client.get_microphone_info()
            print(json.dumps(info, indent=2))

        # ── Speaker ─────────────────────────────────────────────
        if args.set_speaker:
            settings = {}
            for pair in args.set_speaker.split(","):
                if "=" in pair:
                    k, v = pair.split("=", 1)
                    settings[k.strip()] = v.strip()
            await client.set_speaker_settings(**settings)

        if args.speaker_volume is not None:
            await client.set_speaker_settings(volume=args.speaker_volume)

        if args.speaker_settings:
            settings = await client.get_speaker_settings()
            print(json.dumps(settings, indent=2))

        if args.speaker_params:
            params = await client.get_speaker_params()
            print(json.dumps(params, indent=2))

        if args.upload_wav:
            info = await client.upload_speaker_wav(args.upload_wav)
            print(json.dumps(info, indent=2))

        if args.play_wav:
            info = await client.play_speaker_wav(
                args.play_wav, wait=not args.no_wait
            )
            print(json.dumps(info, indent=2))
        elif args.play_speaker:
            info = await client.play_speaker(wait=not args.no_wait)
            print(json.dumps(info, indent=2))

        if args.stop_speaker:
            await client.stop_speaker()
            print("Stop requested")

        if args.wait_speaker:
            info = await client.wait_for_speaker()
            print(json.dumps(info, indent=2))

        if args.clear_speaker:
            await client.clear_speaker()
            print("Clear requested")

        if args.speaker_status:
            status = await client.get_speaker_status()
            print(json.dumps(status, indent=2))

        # ── GPIO ────────────────────────────────────────────────
        if args.pin:
            parts = args.pin.split(":")
            if len(parts) == 2:
                result = await client.gpio.set_mode(int(parts[0]), parts[1])
                print("ok" if result.ok else f"error: {result.error}")
            else:
                print("Invalid pin format. Use: --pin 40:out")

        if args.set_pin:
            parts = args.set_pin.split(":")
            if len(parts) == 2:
                result = await client.gpio.set(int(parts[0]), int(parts[1]))
                print("ok" if result.ok else f"error: {result.error}")
            else:
                print("Invalid set-pin format. Use: --set-pin 40:1")

        if args.get_pin:
            pin = int(args.get_pin)
            result = await client.gpio.get(pin)
            if result.ok:
                print(f"GPIO {pin} = {result.value}")
            else:
                print(f"error: {result.error}")

        if args.gpio_timed:
            parts = args.gpio_timed.split(":")
            if len(parts) == 4:
                pin, value, duration_ms, final_value = (int(p) for p in parts)
                result = await client.gpio.set_timed(
                    pin, value, duration_ms / 1000.0, final_value
                )
                if result.ok:
                    print(
                        f"GPIO {pin} set to {value} for "
                        f"{duration_ms / 1000.0:g}s; final {final_value}"
                    )
                else:
                    print(f"error: {result.error}")
            else:
                print(
                    "Invalid gpio-timed format. "
                    "Use: --gpio-timed 40:0:5000:1"
                )

        if args.gpio_state:
            result = await client.gpio.state()
            if result.ok:
                print(json.dumps(result.raw.get("pins", []), indent=2))
            else:
                print(f"error: {result.error}")

        if args.wait > 0:
            print(f"Waiting {args.wait:g}s for gpio.final events...")
            await asyncio.sleep(args.wait)
            for event in client.drain_events():
                print(json.dumps(event))

        # ── Config ───────────────────────────────────────────────
        if args.config:
            cfg = {}
            for pair in args.config.split(","):
                if "=" in pair:
                    k, v = pair.split("=", 1)
                    cfg[k.strip()] = v.strip()
            await client.set_config(**cfg)

        if args.show_config:
            config = await client.get_config()
            print("── Config ──")
            for k, v in sorted(config.items()):
                print(f"  {k}: {v}")

        if args.schema:
            schema = await client.get_config_schema()
            print("── Config Schema ──")
            for entry in schema.split(","):
                print(f"  {entry}")

        if args.clear_config:
            await client.reset_config()

    except RuntimeError as e:
        print(f"Error: {e}", file=sys.stderr)
        sys.exit(1)
    finally:
        await client.disconnect()


if __name__ == "__main__":
    asyncio.run(main())
