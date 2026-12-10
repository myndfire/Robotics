# Camera Agent

A managed AI agent that controls an ESP32-S3 BLE camera and GPIO pins using natural language. It uses a conversational model for tool calling and a vision model for image understanding; a single multimodal model (the default, `Qwen3-VL-4B-Instruct-4bit`) can serve both roles.

## Architecture

### Model Design

The default setup uses one multimodal model served by vLLM. The two roles are still separate agents, so the vision model can be pointed at a different endpoint or model via environment variables.

```
User: "take a picture and describe it"
   │
   ▼
┌─────────────────────────────────────────────────┐
│  Main Agent (CAMERA_AGENT_MODEL)                │
│  Default: Qwen3-VL-4B-Instruct-4bit via vLLM    │
│  • Conversational reasoning                       │
│  • Tool calling (capture, vision, GPIO tools)     │
│  • Answers user questions                        │
└──────────────────┬──────────────────────────────┘
                   │
       ┌───────────┴───────────┐
       │                       │
       ▼                       ▼
┌─────────────────────────┐      ┌─────────────────┐
│ take_picture            │      │ describe_picture│
│ take_pictures           │      │  (Vision tool)  │
│ take_picture_with_flash │      │                 │
└───────────┬─────────────┘      └────────┬────────┘
            │                             │
            ▼                             ▼
            ApiBLE                        Qwen3-VL
         (BLE device)                  (Vision model)
            │                              │
            ▼                              ▼
        snapshot.jpg                   Description
        (4-6KB JPEG)               (Text from Qwen3-VL)
```

### GPIO Path

```
User: "turn the motor on"
   │
   ▼
Main Agent ──→ set_device("motor", true)
                    │
                    ▼
             HC00 JSON command over BLE
             {"op":"gpio.set",...}
                    │
                    ▼
             ApiBLE (HC00) → GPIO 14 → relay/motor
```

Timed requests use `set_pin_timed` or `set_device_timed` with an explicit
final state:

```
User: "set GPIO 14 low for 5 seconds then high"
   │
   ▼
set_pin_timed(pin=14, value=0, duration_sec=5, final_value=1)
   │
   ▼
HC00 gpio.set_timed → esp_timer on the ESP32
   │
   ├─ drive GPIO 14 low now
   └─ drive GPIO 14 high after 5s
```

Named devices come from `CAMERA_AGENT_GPIO_DEVICES`. There is no separate
GPIO agent: the commands are deterministic, so the main model calls the HC00
tools directly.

### Request Flow

1. **User speaks** → Main agent (text model) interprets intent
2. **Tool selection** → Agent decides which tool(s) to call
3. **Tool execution**:
   - `take_picture`: Uses the shared BLE session, captures a normal JPEG, saves to disk
   - `take_pictures`: Captures a timed series of normal JPEGs over the shared BLE connection
   - `take_picture_with_flash`: Captures using the firmware's atomic flash command
   - `describe_picture`: Reads JPEG, sends to vision model, returns description
   - `set_device`: Looks up a named device and drives it on/off
   - `set_device_timed`: Drives a named device for a duration, then an explicit final state
   - `configure_pin` / `set_pin` / `read_pin`: Raw GPIO mode, write, and read control
   - `set_pin_timed`: Drives a raw pin for a duration, then an explicit final level
4. **Response generation** → Main agent answers using tool results

### BLE Session

The CLI creates one `BleSession` and passes it to every `ManagedAgent.run` as
dependencies. BLE tools are context-aware (`RunContext[BleSession]`) and use
`ctx.deps.session()`.

- The session connects lazily on the first hardware command.
- Camera and GPIO share one BLE connection across prompts.
- An `asyncio.Lock` serializes BLE operations.
- A disconnect or BLE error drops the connection; the next command reconnects.
- The session closes on `exit`, `quit`, EOF, or Ctrl-C.
- Tool calls are forced sequential with `parallel_tool_calls=false`.

### Code Structure

```
camera_agent/
├── src/camera_agent/
│   ├── main.py              # CLI entry point, loads .env
│   ├── agent_factory.py     # Creates ManagedAgent with tools + system prompt
│   ├── ble.py               # Persistent BleSession + reconnect + serialization
│   ├── tools/               # Tools exposed to the agent
│   │   ├── __init__.py      # Re-exports capture, describe, and GPIO tools
│   │   ├── _debug.py        # Shared logging decorator (CAMERA_AGENT_DEBUG)
│   │   ├── capture.py       # take_picture / take_pictures / take_picture_with_flash
│   │   ├── describe.py      # describe_picture: Vision model delegation
│   │   └── gpio.py          # configure_pin / set_pin / read_pin / set_pin_timed / set_device(_timed)
│   └── vision.py            # Vision agent: ManagedAgent + ImageUrl
├── .env                     # Environment variables
├── pyproject.toml           # Dependencies (agent-harness, embedded-system-services)
└── README.md
```

## Prerequisites

| Component | Requirement |
|---|---|
| **Hardware** | ESP32-S3 CAM board with OV2640/OV3660 camera |
| **Firmware** | ApiBLE firmware with HC00 HardwareControl and `flash_snapshot` support flashed on ESP32-S3 |
| **Host OS** | macOS, Linux, or Windows with Bluetooth |
| **Python** | 3.11+ with [uv](https://docs.astral.sh/uv/) |
| **LLM** | vLLM (or any OpenAI-compatible server) serving a multimodal model such as `Qwen3-VL-4B-Instruct-4bit` |

## Setup

### 1. Flash the ApiBLE Firmware

Install PlatformIO once:

```bash
uv tool install platformio==6.1.19
```

Then flash from the firmware app directory:

```bash
cd /path/to/Robotics/firmware/apps/ApiBLE
pio run --target upload
```

The ESP32 will advertise as `ApiBLE` over BLE after boot. Verify by checking the serial monitor:
```bash
pio run --target monitor
# You should see: "Advertising as ApiBLE"
```

### 2. Serve a Model with vLLM

The agent talks to any OpenAI-compatible endpoint. The default configuration targets vLLM on port 8000 with tool calling enabled:

```bash
vllm serve /path/to/Qwen3-VL-4B-Instruct-4bit \
  --served-model-name Qwen3-VL-4B-Instruct-4bit \
  --enable-auto-tool-choice \
  --tool-call-parser hermes
```

Verify the server is up and note the served model name:
```bash
curl http://localhost:8000/v1/models
```

Tool calling is required: without `--enable-auto-tool-choice` and a matching `--tool-call-parser`, the model cannot call the capture tools or `describe_picture`. Ollama remains usable by pointing `CAMERA_AGENT_PROVIDER` / `CAMERA_AGENT_BASE_URL` at it.

### 3. Configure Environment

```bash
cd /path/to/Robotics/camera_agent
cp .env.example .env
```

Edit `.env`:
```bash
# LLM configuration (vLLM exposes an OpenAI-compatible API)
CAMERA_AGENT_PROVIDER=openai
CAMERA_AGENT_MODEL=Qwen3-VL-4B-Instruct-4bit
CAMERA_AGENT_BASE_URL=http://localhost:8000/v1
CAMERA_AGENT_API_KEY=EMPTY

# Vision model (multimodal; can be a different endpoint/model if needed)
CAMERA_AGENT_VISION_MODEL=Qwen3-VL-4B-Instruct-4bit

# BLE device name (must match firmware)
CAMERA_AGENT_DEVICE=ApiBLE

# Named GPIO devices for set_device/set_device_timed (motor on GPIO 14, active-high relay)
CAMERA_AGENT_GPIO_DEVICES={"motor":{"pin":14,"active_high":true}}

# Debug mode (set to 1 to see tool execution)
CAMERA_AGENT_DEBUG=0
```

### 4. Install Dependencies

From the camera_agent directory:

```bash
cd /path/to/Robotics/camera_agent
uv sync
```

If another component's virtualenv is active, run `deactivate` first.

If you previously installed a non-editable copy of the local BLE client, refresh it once:

```bash
uv sync --reinstall-package embedded-system-services
```

This installs:
- `agent-harness` — managed agent framework (from GitHub)
- `embedded-system-services` — BLE client library (local editable dependency)

### 5. Run the Agent

From the camera_agent directory:

```bash
uv run python -m camera_agent.main
```

## Usage

### Basic Commands

```
> take a photo
Photo saved to snapshot.jpg (5619 bytes)

> take a picture and describe it
The image shows an interior space with a patterned carpet...

> take a picture of something moving fast
Photo saved to snapshot.jpg (6120 bytes)

> what color are the walls?
The walls appear to be white or off-white.

> turn the motor on
motor turned on (GPIO 14 = 1)

> turn the motor off
motor turned off (GPIO 14 = 0)

> turn the motor on for 5 seconds then off
motor turned on for 5s; the device will turn it off afterward (GPIO 14).

> set GPIO 14 low for 2 seconds then high
GPIO 14 set to 0 for 2s; the device will set it to 1 afterward.

> configure GPIO 1 as an input and read it
GPIO 1 = 1

> exit
```

### Prompt Patterns

| User Intent | Example Prompt | Tools Called |
|---|---|---|
| Capture only | "take a photo" | `take_picture` |
| Capture with flash | "take a photo with the flash" | `take_picture_with_flash` |
| Timed series | "take 3 photos with 3 seconds between them" | `take_pictures` (`count=3`, `interval_sec=3`) |
| Fast-moving object | "take a picture of something moving fast" | `take_picture` (short exposure applied by default) |
| Describe only | "describe snapshot.jpg" | `describe_picture` |
| Capture + Describe | "take a picture and describe it" | `take_picture` → `describe_picture` |
| Flash + Describe | "take a picture with the flash and describe it" | `take_picture_with_flash` → `describe_picture` |
| Question about image | "is there a carpet?" | `describe_picture` |
| Conditional | "if you see a cat, say meow" | `take_picture` → `describe_picture` → reasoning |
| Named device on/off | "turn the motor on" | `set_device` (`name="motor"`, `on=true`) |
| Named device timed | "turn the motor on for 5 seconds then off" | `set_device_timed` (`on=true`, `duration_sec=5`, `final_on=false`) |
| Configure pin | "configure GPIO 1 as an output" | `configure_pin` (`pin=1`, `mode="out"`) |
| Write pin | "set GPIO 1 high" | `set_pin` (`pin=1`, `value=1`) |
| Timed pin | "set GPIO 14 low for 5 seconds then high" | `set_pin_timed` (`value=0`, `duration_sec=5`, `final_value=1`) |
| Read pin | "configure GPIO 1 as input and read it" | `configure_pin` → `read_pin` |

## Configuration

| Variable | Default | Description |
|---|---|---|
| `CAMERA_AGENT_PROVIDER` | `openai` | Provider name; `openai` for vLLM's OpenAI-compatible API |
| `CAMERA_AGENT_MODEL` | `Qwen3-VL-4B-Instruct-4bit` | Main model for conversation and tool calling |
| `CAMERA_AGENT_BASE_URL` | `http://localhost:8000/v1` | OpenAI-compatible endpoint (vLLM) |
| `CAMERA_AGENT_API_KEY` | `EMPTY` | API key; vLLM accepts any non-empty value |
| `CAMERA_AGENT_VISION_MODEL` | `Qwen3-VL-4B-Instruct-4bit` | Vision model for image description |
| `CAMERA_AGENT_VISION_PROVIDER` | falls back to `CAMERA_AGENT_PROVIDER` | Optional provider override for the vision agent |
| `CAMERA_AGENT_VISION_BASE_URL` | falls back to `CAMERA_AGENT_BASE_URL` | Optional endpoint override for the vision agent |
| `CAMERA_AGENT_VISION_API_KEY` | falls back to `CAMERA_AGENT_API_KEY` | Optional API key override for the vision agent |
| `CAMERA_AGENT_DEVICE` | `ApiBLE` | BLE device name to scan for (camera and GPIO) |
| `CAMERA_AGENT_GPIO_DEVICES` | `{}` | JSON map of named devices for `set_device`/`set_device_timed`, e.g. `{"motor":{"pin":14,"active_high":true}}`. Reserved board pins are rejected. |
| `CAMERA_AGENT_AEC` | `off` | Auto-exposure applied on capture (`on`/`off`) |
| `CAMERA_AGENT_SHUTTER` | `300` | Exposure value applied on capture (lower = less motion blur, darker) |
| `CAMERA_AGENT_GAIN` | `20` | Sensor gain applied on capture (higher = brighter, noisier) |
| `CAMERA_AGENT_BLE_MTU` | `517` | Local ATT MTU cap (23–517) for faster BLE transfer |
| `CAMERA_AGENT_CHUNK_DELAY_MS` | `2` | BLE notify chunk delay in ms (lower = faster transfer) |
| `CAMERA_AGENT_DEBUG` | `0` | Enable tool execution logging (1/true/yes) |

## Debug Mode

Set `CAMERA_AGENT_DEBUG=1` in `.env` to see tool execution:

```
> take a photo
🔧  [take_picture] start  args={'output_path': 'snapshot.jpg'}
Scanning for 'ApiBLE'...
Found: ApiBLE
Connected: True (ATT MTU: 247)
Camera settings sent: aec=off,shutter=300,gain=20,ble_mtu=517,chunk_delay_ms=2
Frame saved: snapshot.jpg (5619 bytes)
🔧  [take_picture] end  success=True  duration=2.341s
Photo saved to snapshot.jpg (5619 bytes)
```

**Useful for:**
- Confirming the LLM actually calls tools (not just talks about them)
- Seeing what arguments the LLM passes
- Measuring BLE capture vs vision inference latency
- Diagnosing why a tool was skipped or failed

## Troubleshooting

| Symptom | Cause | Fix |
|---|---|---|
| `Device 'ApiBLE' not found` | Board not powered / not advertising | Check USB, press RST, verify firmware flashed |
| Flash capture times out | Firmware predates `flash_snapshot` | Reflash the current ApiBLE firmware |
| `Vision model '...' returned 404` | Served model name mismatch | Check `curl http://localhost:8000/v1/models` and match `CAMERA_AGENT_VISION_MODEL` to the served name |
| `Could not reach the model server` | vLLM not running / wrong `CAMERA_AGENT_BASE_URL` | Start vLLM and verify with `curl http://localhost:8000/v1/models` |
| Agent describes things not in photo | Main model hallucinating | Check `describe_picture` output in debug mode; vision model sees pixels, main model only sees text |
| Agent takes 2+ photos for 1 request | Main model misunderstanding | System prompt says "exactly once"; shorten prompt if too complex |
| Agent outputs raw JSON instead of calling tool | Tool calling disabled on the server, or prompt too long | Restart vLLM with `--enable-auto-tool-choice --tool-call-parser hermes`; keep the prompt concise |
| Description seems wrong | Vision model misidentifying | Expected for small objects in 320x240 frames; increase camera quality in firmware |
| Fast object still blurry | Shutter too long | Lower `CAMERA_AGENT_SHUTTER` (e.g. 150) and raise `CAMERA_AGENT_GAIN` to compensate; tune per scene via `take_picture(shutter=..., gain=...)` |
| Fast-motion shot too dark / noisy | Gain/ISO too low or high | Raise `shutter` or `gain`; for noise, raise `shutter` and lower `gain` |
| Board connects but no image received | Missing BLE2902 descriptor | Verify CCCD on CA03 characteristic in firmware |
| `Unknown device 'motor'` | `CAMERA_AGENT_GPIO_DEVICES` unset or missing the device | Add the device mapping to `.env` and restart the agent |
| `CAMERA_AGENT_GPIO_DEVICES is not valid JSON` | Malformed JSON in `.env` | Fix the JSON object syntax, e.g. `{"motor":{"pin":14,"active_high":true}}` |
| `uses reserved pin` | Device mapped to a camera/USB/TF/flash/BOOT pin | Use GPIO 14 or 1 (GPIO 0 is BOOT, 3 is flash, 4-13/15-18 camera, 19-20 USB, 38-40 TF) |
| GPIO write has no visible effect | Load not wired as expected or pin is reserved | Verify the relay/motor wiring and use a free pin such as GPIO 14 |
| `GPIO X is not configured` | Read attempted before mode setup | Call `configure_pin` with `in` or `ain` first, then `read_pin` |
| `HardwareControl service unavailable` | Firmware does not expose HC00 | Reflash `firmware/apps/ApiBLE` |
| `Firmware does not support 'gpio.set_timed'` | Old ApiBLE firmware | Reflash `firmware/apps/ApiBLE` |
| `BLE MTU too small for command` | Negotiated MTU is too small | Reconnect so the host negotiates a larger MTU; HC00 requires sufficient MTU |
| `invalid_json` / `unknown_op` | Firmware/client protocol mismatch | Reflash both firmware and host code; they are not backward compatible |
| Timed action final state not observed | The agent tool returns after acceptance; events are not surfaced to the chat | Use `test_api_ble.py --gpio-timed ... --wait N` to keep the BLE session open and print `gpio.final` events |
| BLE scans/connects on every command | The process is using the old per-call session code | Restart with the current `camera_agent` code; one `BleSession` should be reused across prompts |
| BLE session cannot connect | Device is off or out of range | The next hardware command retries; check power and `CAMERA_AGENT_DEVICE` |
| Other commands wait during `take_pictures` | The shared BLE session lock is held for the whole series | Expected; the connection is busy until the series finishes |

## Architecture Details

### Why Two Agents?

| Model | Role | Input | Output |
|---|---|---|---|
| **Qwen3-VL-4B-Instruct-4bit** | Conversation, tool calling | Text prompt | Tool calls + text answer |
| **Qwen3-VL-4B-Instruct-4bit** | Image understanding | JPEG pixels | Text description |

The two roles run as separate `ManagedAgent` instances so the vision model can be swapped independently (via `CAMERA_AGENT_VISION_*`) without touching the conversational agent. A multimodal model like Qwen3-VL serves both roles in the default setup; if you use a text-only main model, point the vision agent at a separate vision model instead.

### Data Flow

```
User Text
    │
    ▼
┌─────────────┐     ┌─────────────┐     ┌─────────────┐
│ Main Agent  │────→│ capture tool│────→│ ApiBLE     │
│ (Qwen3-VL)  │     │ (BLE tool)  │     │ (Hardware)  │
└─────────────┘     └─────────────┘     └──────┬──────┘
    │                                            │
    │         ┌──────────────────────────────────┘
    │         │
    │    snapshot.jpg (JPEG)
    │         │
    │    ┌────┴────┐
    └───→│ describe│────→ Qwen3-VL (vision model)
         │ _picture│         └──→ Text description
         └────┬────┘
              │
    ┌─────────┘
    ▼
User Answer (text, based on description)
```

### Tool Design

**`take_picture` (capture.py):**
- No vision capability — only moves bytes from ESP32 to disk
- Applies fast-motion exposure settings by default (`aec=off`, `shutter=300`, `gain=20`) to freeze moving objects, plus BLE throughput knobs (`ble_mtu=517`, `chunk_delay_ms=2`) for a faster transfer. All are persisted in firmware NVS and overridable per-call (the model can pass `shutter`/`gain`) or via `CAMERA_AGENT_*` env vars.
- Never enables the flash.
- Returns: `"Photo saved to {path} ({size} bytes)"`
- Overwrites existing file (by design)

**`take_pictures` (capture.py):**
- Normal photos only — never uses flash.
- Uses one BLE connection for the whole series.
- Captures `count` photos and sleeps `interval_sec` between completed captures; no delay after the last photo.
- Saves `photo1.jpg`, `photo2.jpg`, etc. by default.
- Returns a confirmation listing the saved paths and sizes.

**`take_picture_with_flash` (capture.py):**
- Separate tool for explicit flash requests only.
- Sends one `flash_snapshot` command; firmware enables flash, waits for exposure, copies the frame, disables flash, then streams it.
- Returns: `"Photo saved to {path} ({size} bytes, flash on)"`
- The model must not infer flash from low light or call it for ordinary photos.

**`describe_picture` (describe.py):**
- No BLE capability — only reads file and calls vision model
- Returns: Description text or error message
- Vision model is a separate `ManagedAgent` using `ImageUrl` prompt

**GPIO tools (gpio.py):**
- All GPIO tools use the HC00 HardwareControl JSON service over BLE.
- `set_pin_timed(pin, value, duration_sec, final_value)` sends one
  `gpio.set_timed` command. The ESP32 owns the timer, holds `value` for the
  duration, then drives `final_value`. The command returns immediately.
- `set_device_timed(name, on, duration_sec, final_on)` maps a named device to
  its pin and active-high/active-low setting, then sends `gpio.set_timed`.
- `set_device(name, on)` is the indefinite on/off variant.
- `configure_pin`, `set_pin`, and `read_pin` provide raw pin control.
- The final state is always required for timed tools. If the user does not
  specify it, the model asks rather than guessing.
- The device emits a `gpio.final` event when the final state is applied.
- Named devices reject reserved pins (`0`, `3`, `4-13`, `15-20`, `38-40`,
  `45-46`) so a bad config cannot drive the camera, flash, USB, TF card, or
  boot/strap pins.
- On the nulllaborg ESP32-S3-CAM, free pins include GPIO 1 and 14. GPIO 0 is
  the BOOT strap, GPIO 3 is the flash LED, GPIO 4-13/15-18 are the camera,
  GPIO 19-20 are USB, and GPIO 38-40 are the TF card.

**Why no GPIO agent?** GPIO commands are deterministic and need no vision or separate model, so an extra specialist agent would only add latency and a failure point. The main model calls these tools directly.

**Separation of concerns:** Each tool does one thing. The LLM composes them.

## Development

### Adding a New Tool

1. Create handler in `src/camera_agent/tools/`:
```python
# tools/my_tool.py
from camera_agent.tools._debug import log_tool_call

@log_tool_call
async def my_tool(param: str) -> str:
    return f"Result: {param}"
```

2. Export in `src/camera_agent/tools/__init__.py`:
```python
from camera_agent.tools.my_tool import my_tool
__all__ = [
    "take_picture",
    "take_pictures",
    "take_picture_with_flash",
    "describe_picture",
    "my_tool",
    "log_tool_call",
]
```

3. Register in `src/camera_agent/agent_factory.py`:
```python
from camera_agent.tools import my_tool
# ...
.with_tools(ToolRegistry().add_many(
    take_picture, take_pictures, take_picture_with_flash, describe_picture, my_tool))
```

### Testing Without Hardware

You can test the vision pipeline without the ESP32:
```python
from camera_agent.vision import describe_image

with open("existing_photo.jpg", "rb") as f:
    result = await describe_image(f.read(), "What do you see?")
    print(result.description)
```

## Related Projects

| Project | Relationship |
|---|---|
| [pydanticai-fluent](https://github.com/myndfire/pydanticai-fluent) | Agent framework (`agent-harness`) |
| [Robotics/firmware](https://github.com/myndfire/Robotics) | ESP32-S3 firmware (ApiBLE, device drivers) |
| [Robotics/python-libs](https://github.com/myndfire/Robotics/tree/main/python-libs) | BLE client library (`embedded-system-services`) |

## License

Apache 2.0 — See the [project README](../README.md#license)
