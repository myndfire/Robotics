#!/usr/bin/env python3
"""Live check for the vision orchestrator agent.

Runs in layers:

1. Wiring checks (no hardware, no model): shared HTTP locks, shared BLE
   sessions, thin delegation from orchestrator tools to specialist handles,
   and per-agent tracing attachment with content capture disabled.
2. Board checks (hardware, no model): ping each HTTP board configured through
   CAMERA_AGENT_* / RELAY_AGENT_*.
3. Prompt check (hardware + model): run one orchestration turn when
   VISION_ORCHESTRATOR_TEST_PROMPT is set.

Run from Agents/vision_orchestrator_agent/:

    uv run python tests/live_check.py

    VISION_ORCHESTRATOR_TEST_PROMPT="what does the camera see?" \
        uv run python tests/live_check.py
"""

from __future__ import annotations

import asyncio
import os
import sys
from types import SimpleNamespace

from dotenv import load_dotenv

load_dotenv()

from agent_harness.memory import InMemoryProvider, MessageHistory
from agent_observability import AgentTracing
from camera_agent.agent_factory import (
    create_agent as create_camera_agent,
    resolve_memory_enabled as resolve_camera_memory_enabled,
)
from camera_agent.http import HttpDevice
from camera_agent.specialist import (
    CameraSpecialist,
    resolve_endpoint as resolve_camera_endpoint,
)
from embedded_system_services import BoardEndpoint, BoardHub
from relay_agent.agent_factory import create_agent as create_relay_agent
from relay_agent.config import (
    HttpSettings,
    resolve_memory_enabled as resolve_relay_memory_enabled,
)
from relay_agent.http import HttpSession
from relay_agent.specialist import (
    RelaySpecialist,
    resolve_endpoint as resolve_relay_endpoint,
)
from vision_orchestrator_agent.agent_factory import create_agent
from vision_orchestrator_agent.config import (
    resolve_conversation_id,
    resolve_memory_enabled as resolve_orchestrator_memory_enabled,
)
from vision_orchestrator_agent.deps import OrchestratorDeps
from vision_orchestrator_agent.tools import ask_camera_agent, ask_relay_agent

_failures: list[str] = []


def check(name: str, ok: bool, detail: str) -> None:
    """Print one result line and remember a failure."""
    print(f"{'PASS' if ok else 'FAIL'}  {name}: {detail}")
    if not ok:
        _failures.append(name)


async def _close_quietly(*closers) -> None:
    for closer in closers:
        try:
            await closer()
        except Exception:
            pass


async def wiring_checks() -> None:
    """Verify lock and BLE session sharing on the shared BoardHub."""
    http_a = BoardEndpoint(transport="http", host="10.0.0.1")
    http_b = BoardEndpoint(transport="http", host="10.0.0.2")
    http_a_relay = BoardEndpoint(transport="http", host="10.0.0.1")
    ble_x = BoardEndpoint(transport="ble", device_name="ApiBLE")
    ble_x_relay = BoardEndpoint(transport="ble", device_name="ApiBLE")
    ble_y = BoardEndpoint(transport="ble", device_name="Other")

    hub = BoardHub()
    check(
        "locks: different boards",
        hub.lock_for(http_a.key) is not hub.lock_for(http_b.key),
        "two HTTP hosts get different locks",
    )
    check(
        "locks: same HTTP board",
        hub.lock_for(http_a.key) is hub.lock_for(http_a_relay.key),
        "same HTTP host and port share one lock",
    )
    check(
        "locks: same BLE device",
        hub.lock_for(ble_x.key) is hub.lock_for(ble_x_relay.key),
        "same BLE name shares one lock",
    )
    check(
        "sessions: shared BLE device",
        hub.ble_session("ApiBLE") is hub.ble_session("ApiBLE"),
        "one session object for one device",
    )
    check(
        "sessions: separate BLE devices",
        hub.ble_session("ApiBLE") is not hub.ble_session("Other"),
        "independent sessions for different devices",
    )
    await hub.close()
    check("sessions: close", True, "shared BLE sessions close cleanly")


class _FakeSpecialist:
    """Minimal specialist handle recording delegated calls."""

    def __init__(self, reply: str):
        self.reply = reply
        self.calls: list[tuple[str, str]] = []

    async def ask(self, task: str, conversation_id: str = "default") -> str:
        self.calls.append((task, conversation_id))
        return self.reply


async def orchestrator_checks() -> None:
    """Verify the orchestrator exposes only thin delegation handles."""
    camera = _FakeSpecialist("camera says hi")
    relay = _FakeSpecialist("relay says ok")
    deps = OrchestratorDeps(camera=camera, relay=relay, conversation_id="abc")
    ctx = SimpleNamespace(deps=deps)

    camera_reply = await ask_camera_agent(ctx, "look")
    relay_reply = await ask_relay_agent(ctx, "pump on")
    check(
        "delegate camera",
        camera_reply == "camera says hi" and camera.calls == [("look", "abc")],
        "passes task and conversation id to the camera handle",
    )
    check(
        "delegate relay",
        relay_reply == "relay says ok" and relay.calls == [("pump on", "abc")],
        "passes task and conversation id to the relay handle",
    )

    raw = create_agent().get_agent()
    toolset = getattr(raw, "_function_toolset", None)
    tool_names = sorted(getattr(toolset, "tools", {}).keys()) if toolset else []
    check(
        "orchestrator tools",
        tool_names == ["ask_camera_agent", "ask_relay_agent"],
        f"tools={tool_names}",
    )


async def memory_checks() -> None:
    """Verify memory flags default off and specialists attach memory only on."""
    resolvers = (
        ("CAMERA_AGENT", resolve_camera_memory_enabled),
        ("RELAY_AGENT", resolve_relay_memory_enabled),
        ("VISION_ORCHESTRATOR", resolve_orchestrator_memory_enabled),
    )
    flag_keys = [f"{prefix}_MEMORY_ENABLED" for prefix, _ in resolvers]
    env_keys = flag_keys + [
        "CAMERA_AGENT_HTTP_HOST",
        "CAMERA_AGENT_TRANSPORT",
        "CAMERA_AGENT_OTEL_ENABLED",
        "RELAY_AGENT_HTTP_HOST",
        "RELAY_AGENT_TRANSPORT",
        "RELAY_AGENT_OTEL_ENABLED",
        "RELAY_AGENT_RELAYS",
    ]
    saved = {key: os.environ.get(key) for key in env_keys}
    hub = BoardHub()
    specialists = []
    try:
        parse_ok = True
        for prefix, resolver in resolvers:
            key = f"{prefix}_MEMORY_ENABLED"
            os.environ.pop(key, None)
            parse_ok = parse_ok and resolver() is False
            for raw in ("1", "true", "TRUE", " yes "):
                os.environ[key] = raw
                parse_ok = parse_ok and resolver() is True
            for raw in ("0", "false", "no", "off", "", "on"):
                os.environ[key] = raw
                parse_ok = parse_ok and resolver() is False
        check(
            "memory flags",
            parse_ok,
            "default off; 1/true/yes enable; other values disable",
        )

        os.environ["CAMERA_AGENT_HTTP_HOST"] = "127.0.0.1"
        os.environ["CAMERA_AGENT_TRANSPORT"] = "http"
        os.environ["CAMERA_AGENT_OTEL_ENABLED"] = "0"
        os.environ["RELAY_AGENT_HTTP_HOST"] = "127.0.0.1"
        os.environ["RELAY_AGENT_TRANSPORT"] = "http"
        os.environ["RELAY_AGENT_OTEL_ENABLED"] = "0"
        os.environ["RELAY_AGENT_RELAYS"] = ""

        for key in flag_keys:
            os.environ[key] = "0"
        camera_off = CameraSpecialist.from_env(hub)
        relay_off = RelaySpecialist.from_env(hub)
        specialists.extend((camera_off, relay_off))
        off_ok = (
            camera_off._memory is None
            and getattr(camera_off._agent, "_short_term_memory", None) is None
            and relay_off._memory is None
            and getattr(relay_off._agent, "_short_term_memory", None) is None
        )

        os.environ["CAMERA_AGENT_MEMORY_ENABLED"] = "1"
        os.environ["RELAY_AGENT_MEMORY_ENABLED"] = "1"
        camera_on = CameraSpecialist.from_env(hub)
        relay_on = RelaySpecialist.from_env(hub)
        specialists.extend((camera_on, relay_on))
        on_ok = (
            isinstance(camera_on._memory, InMemoryProvider)
            and camera_on._agent._short_term_memory is camera_on._memory
            and isinstance(relay_on._memory, InMemoryProvider)
            and relay_on._agent._short_term_memory is relay_on._memory
        )
        check(
            "specialist memory wiring",
            off_ok and on_ok,
            "memory off attaches no provider; on attaches InMemoryProvider",
        )
    except Exception as exc:
        check("memory flags", False, f"{type(exc).__name__}: {exc}")
    finally:
        await _close_quietly(*(specialist.close for specialist in specialists))
        await _close_quietly(hub.close)
        for key, value in saved.items():
            if value is None:
                os.environ.pop(key, None)
            else:
                os.environ[key] = value


async def tracing_checks() -> None:
    """Verify each agent has its own name and receives its observability stack."""
    prefixes = ("CAMERA_AGENT", "RELAY_AGENT", "VISION_ORCHESTRATOR")
    saved = {
        key: value
        for key, value in os.environ.items()
        if any(key.startswith(f"{prefix}_OTEL_") for prefix in prefixes)
    }
    tracings: list[AgentTracing | None] = []
    try:
        for key in saved:
            del os.environ[key]
        for prefix in prefixes:
            os.environ[f"{prefix}_OTEL_ENABLED"] = "1"
            os.environ[f"{prefix}_OTEL_ENDPOINT"] = "http://localhost:4317"
        camera_tracing = AgentTracing.from_env(
            "CAMERA_AGENT", default_service_name="camera-agent"
        )
        relay_tracing = AgentTracing.from_env(
            "RELAY_AGENT", default_service_name="relay-agent"
        )
        orchestrator_tracing = AgentTracing.from_env(
            "VISION_ORCHESTRATOR",
            default_service_name="vision-orchestrator-agent",
        )
        tracings = [camera_tracing, relay_tracing, orchestrator_tracing]
        if not all(tracings):
            check("tracing setup", False, "expected all three tracings enabled")
            return
        agents = (
            (
                "camera",
                create_camera_agent(
                    "http", observability=camera_tracing.observability
                ),
                camera_tracing,
            ),
            (
                "relay",
                create_relay_agent(
                    "http", observability=relay_tracing.observability
                ),
                relay_tracing,
            ),
            (
                "orchestrator",
                create_agent(observability=orchestrator_tracing.observability),
                orchestrator_tracing,
            ),
        )
        for role, managed, tracing in agents:
            raw = managed.get_agent()
            instrument = getattr(raw, "instrument", None)
            check(
                f"tracing wiring: {role}",
                raw.name == role
                and managed.observability is tracing.observability
                and instrument is not None
                and getattr(instrument, "include_content", None) is False,
                f"agent.name={raw.name!r} service={tracing.service_name} "
                "include_content=False",
            )
    except Exception as exc:
        check("tracing wiring", False, f"{type(exc).__name__}: {exc}")
    finally:
        await _close_quietly(
            *(tracing.shutdown for tracing in tracings if tracing is not None)
        )
        for key in list(os.environ):
            if any(key.startswith(f"{prefix}_OTEL_") for prefix in prefixes):
                del os.environ[key]
        os.environ.update(saved)


async def board_checks(
    camera_endpoint: BoardEndpoint, relay_endpoint: BoardEndpoint
) -> None:
    """Ping each HTTP board; BLE boards are reported and skipped."""
    for role, endpoint in (
        ("camera", camera_endpoint),
        ("relay", relay_endpoint),
    ):
        if endpoint.transport != "http":
            check(f"{role} board", True, f"{endpoint.describe()} (ping skipped)")
            continue
        if role == "camera":
            session = HttpDevice(
                host=endpoint.host,
                port=endpoint.port,
                expected_id=endpoint.expected_id,
                timeout=endpoint.timeout,
            )
        else:
            session = HttpSession(
                HttpSettings(
                    host=endpoint.host,
                    port=endpoint.port,
                    timeout=endpoint.timeout,
                    expected_id=endpoint.expected_id,
                )
            )
        try:
            async with session.session() as client:
                info = await client.info()
            check(f"{role} board", bool(info.id), f"id={info.id} ip={info.ip}")
        except Exception as exc:
            check(f"{role} board", False, f"{type(exc).__name__}: {exc}")
        finally:
            await _close_quietly(session.close)


async def prompt_check() -> None:
    """Run one end-to-end orchestration turn when a prompt is configured."""
    prompt = os.getenv("VISION_ORCHESTRATOR_TEST_PROMPT", "").strip()
    if not prompt:
        return

    hub = BoardHub()
    camera = None
    relay = None
    try:
        camera = CameraSpecialist.from_env(hub)
        relay = RelaySpecialist.from_env(hub)
        conversation_id = resolve_conversation_id()
        deps = OrchestratorDeps(
            camera=camera,
            relay=relay,
            conversation_id=conversation_id,
        )
        agent = create_agent()
        result = await agent.run(
            prompt,
            MessageHistory(),
            f"orchestrator-{conversation_id}",
            deps=deps,
        )
        output = str(result.output or "").strip()
        check(
            "orchestrator prompt",
            bool(output),
            output.replace("\n", " | ")[:300],
        )
    except Exception as exc:
        check("orchestrator prompt", False, f"{type(exc).__name__}: {exc}")
    finally:
        closers = [hub.close]
        if camera is not None:
            closers.insert(0, camera.close)
        if relay is not None:
            closers.insert(1, relay.close)
        await _close_quietly(*closers)


async def main() -> int:
    await wiring_checks()
    await orchestrator_checks()
    await memory_checks()
    await tracing_checks()

    try:
        camera_endpoint = resolve_camera_endpoint()
        relay_endpoint = resolve_relay_endpoint()
    except Exception as exc:
        check("endpoints", False, f"{type(exc).__name__}: {exc}")
    else:
        shared = "shared" if camera_endpoint.key == relay_endpoint.key else "separate"
        check(
            "endpoints",
            True,
            f"camera={camera_endpoint.describe()} "
            f"relay={relay_endpoint.describe()} board={shared}",
        )
        await board_checks(camera_endpoint, relay_endpoint)
        await prompt_check()

    print()
    if _failures:
        print(f"{len(_failures)} failed: {', '.join(_failures)}")
        return 1
    print("All checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
