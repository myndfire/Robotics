#!/usr/bin/env python3
"""Offline live check for the host-side agent observability package.

Runs with no collector, no hardware, and no model server. It verifies:

1. Prefixed environment parsing and defaults.
2. Validation errors for malformed endpoint, headers, and sample rate.
3. Independent per-agent pipeline construction.
4. PydanticAI instrumentation attachment with content capture off by default
   and opt-in per agent.
5. Batched span export on shutdown and idempotent shutdown.

Run from any agent directory whose virtualenv has ``agent-observability``
installed, for example:

    cd Agents/vision_orchestrator_agent
    uv run python ../Observability/tests/live_check.py
"""

from __future__ import annotations

import asyncio
import os
import sys
from contextlib import contextmanager

from agent_observability import AgentTracing, OtelSettings
from opentelemetry import trace as otel_trace
from opentelemetry.sdk.trace.export.in_memory_span_exporter import (
    InMemorySpanExporter,
)

import agent_observability.tracing as tracing_module

_PREFIXES = (
    "CAMERA_AGENT",
    "RELAY_AGENT",
    "VISION_ORCHESTRATOR",
    "TEST_AGENT",
)
_FAILURES: list[str] = []


def check(name: str, ok: bool, detail: str) -> None:
    """Print one result line and remember a failure."""
    print(f"{'PASS' if ok else 'FAIL'}  {name}: {detail}")
    if not ok:
        _FAILURES.append(name)


@contextmanager
def clean_agent_env(updates: dict[str, str] | None = None):
    """Run with selected OTEL variables set and all others cleared."""
    saved = {
        key: value
        for key, value in os.environ.items()
        if any(key.startswith(f"{prefix}_OTEL_") for prefix in _PREFIXES)
    }
    try:
        for key in saved:
            del os.environ[key]
        if updates:
            os.environ.update(updates)
        yield
    finally:
        for key in list(os.environ):
            if any(key.startswith(f"{prefix}_OTEL_") for prefix in _PREFIXES):
                del os.environ[key]
        os.environ.update(saved)


class _CapturingExporter(InMemorySpanExporter):
    """In-memory exporter that records constructor arguments."""

    instances: list["_CapturingExporter"] = []

    def __init__(self, **kwargs) -> None:
        super().__init__()
        self.kwargs = kwargs
        type(self).instances.append(self)


@contextmanager
def fake_otlp_exporter():
    """Replace the OTLP gRPC exporter with an in-memory exporter."""
    _CapturingExporter.instances = []
    original = tracing_module.OTLPSpanExporter
    tracing_module.OTLPSpanExporter = _CapturingExporter
    try:
        yield _CapturingExporter.instances
    finally:
        tracing_module.OTLPSpanExporter = original


def config_checks() -> None:
    """Verify enabled defaults, truthy forms, custom values and validation."""
    with clean_agent_env():
        defaults = {
            "CAMERA_AGENT": "camera-agent",
            "RELAY_AGENT": "relay-agent",
            "VISION_ORCHESTRATOR": "vision-orchestrator-agent",
        }
        enabled_ok = True
        details = []
        for prefix, service in defaults.items():
            settings = OtelSettings.from_env(
                prefix, default_service_name=service
            )
            ok = (
                settings.enabled is True
                and settings.endpoint == "http://localhost:4317"
                and settings.service_name == service
                and settings.headers == {}
                and settings.sample_rate == 1.0
                and settings.include_content is False
            )
            enabled_ok = enabled_ok and ok
            details.append(f"{prefix}={settings.enabled}")
        check(
            "enabled by default",
            enabled_ok,
            f"unset *_OTEL_ENABLED resolves enabled defaults; {', '.join(details)}",
        )

    with clean_agent_env(
        {
            "TEST_AGENT_OTEL_ENABLED": "0",
            "TEST_AGENT_OTEL_ENDPOINT": "not a url",
            "TEST_AGENT_OTEL_HEADERS": "not-json",
            "TEST_AGENT_OTEL_SAMPLE_RATE": "9",
        }
    ):
        try:
            tracing = AgentTracing.from_env(
                "TEST_AGENT", default_service_name="test-agent"
            )
            check(
                "disabled ignores invalid values",
                tracing is None,
                "malformed endpoint/headers/sample rate are not parsed",
            )
        except Exception as exc:
            check(
                "disabled ignores invalid values",
                False,
                f"{type(exc).__name__}: {exc}",
            )

    truthy_ok = True
    for raw in ("1", "true", "TRUE", " yes "):
        with clean_agent_env({"TEST_AGENT_OTEL_ENABLED": raw}):
            truthy_ok = (
                OtelSettings.from_env(
                    "TEST_AGENT", default_service_name="test-agent"
                ).enabled
                and truthy_ok
            )
    falsy_ok = True
    for raw in ("0", "false", "no", "off", "", "on"):
        with clean_agent_env({"TEST_AGENT_OTEL_ENABLED": raw}):
            falsy_ok = (
                not OtelSettings.from_env(
                    "TEST_AGENT", default_service_name="test-agent"
                ).enabled
                and falsy_ok
            )
    check(
        "enabled truthy/falsy forms",
        truthy_ok and falsy_ok,
        "1/true/yes enable; 0/false/no/off/empty/other disable",
    )

    content_truthy_ok = True
    for raw in ("1", "true", "TRUE", " yes "):
        with clean_agent_env({"TEST_AGENT_OTEL_INCLUDE_CONTENT": raw}):
            content_truthy_ok = (
                OtelSettings.from_env(
                    "TEST_AGENT", default_service_name="test-agent"
                ).include_content
                and content_truthy_ok
            )
    content_falsy_ok = True
    for raw in ("0", "false", "no", "off", "", "on"):
        with clean_agent_env({"TEST_AGENT_OTEL_INCLUDE_CONTENT": raw}):
            content_falsy_ok = (
                not OtelSettings.from_env(
                    "TEST_AGENT", default_service_name="test-agent"
                ).include_content
                and content_falsy_ok
            )
    check(
        "content capture truthy/falsy forms",
        content_truthy_ok and content_falsy_ok,
        "1/true/yes enable; 0/false/no/off/empty/other disable",
    )

    with clean_agent_env():
        settings = OtelSettings.from_env(
            "TEST_AGENT", default_service_name="test-agent"
        )
        check(
            "enabled defaults",
            settings.enabled
            and settings.endpoint == "http://localhost:4317"
            and settings.service_name == "test-agent"
            and settings.headers == {}
            and settings.sample_rate == 1.0
            and settings.include_content is False,
            repr(settings),
        )

    with clean_agent_env(
        {
            "TEST_AGENT_OTEL_ENABLED": "yes",
            "TEST_AGENT_OTEL_ENDPOINT": " localhost:4317/ ",
            "TEST_AGENT_OTEL_SERVICE_NAME": " custom-service ",
            "TEST_AGENT_OTEL_HEADERS": '{"x-api-key":"secret","x-num":7}',
            "TEST_AGENT_OTEL_SAMPLE_RATE": "0.25",
            "TEST_AGENT_OTEL_INCLUDE_CONTENT": "1",
        }
    ):
        settings = OtelSettings.from_env(
            "TEST_AGENT", default_service_name="test-agent"
        )
        check(
            "custom values parsed",
            settings.enabled
            and settings.endpoint == "http://localhost:4317"
            and settings.service_name == "custom-service"
            and settings.headers == {"x-api-key": "secret", "x-num": "7"}
            and settings.sample_rate == 0.25
            and settings.include_content is True,
            repr(settings),
        )

    with clean_agent_env(
        {
            "TEST_AGENT_OTEL_ENABLED": "1",
            "TEST_AGENT_OTEL_ENDPOINT": (
                "https://collector.example.com:4317/"
            ),
        }
    ):
        settings = OtelSettings.from_env(
            "TEST_AGENT", default_service_name="test-agent"
        )
        check(
            "https endpoint normalized",
            settings.endpoint == "https://collector.example.com:4317",
            settings.endpoint,
        )

    with clean_agent_env({"TEST_AGENT_OTEL_ENABLED": "1"}):
        blank = OtelSettings.from_env(
            "TEST_AGENT", default_service_name="test-agent"
        )
        check(
            "service name fallback",
            blank.service_name == "test-agent",
            f"empty/unset -> {blank.service_name}",
        )

    bad_cases = (
        ("ENDPOINT", "ftp://localhost:4317", "unsupported scheme"),
        ("ENDPOINT", "http://localhost", "missing port"),
        ("ENDPOINT", "http://localhost:4317/v1/traces", "path present"),
        ("ENDPOINT", "http://localhost:4317?x=1", "query present"),
        ("ENDPOINT", "http://localhost:notaport", "non-numeric port"),
        ("HEADERS", "[1,2]", "non-object JSON"),
        ("HEADERS", "{bad", "invalid JSON"),
        ("SAMPLE_RATE", "1.5", "above range"),
        ("SAMPLE_RATE", "-0.1", "below range"),
        ("SAMPLE_RATE", "abc", "non-numeric"),
        ("SAMPLE_RATE", "nan", "NaN"),
    )
    for suffix, value, label in bad_cases:
        with clean_agent_env(
            {
                "TEST_AGENT_OTEL_ENABLED": "1",
                f"TEST_AGENT_OTEL_{suffix}": value,
            }
        ):
            try:
                OtelSettings.from_env(
                    "TEST_AGENT", default_service_name="test-agent"
                )
            except ValueError as exc:
                ok = f"TEST_AGENT_OTEL_{suffix}" in str(exc)
                detail = str(exc)
            except Exception as exc:
                ok = False
                detail = f"unexpected {type(exc).__name__}: {exc}"
            else:
                ok = False
                detail = "expected ValueError"
            check(f"validation {suffix}: {label}", ok, detail)


async def pipeline_checks() -> None:
    """Verify independent per-agent pipelines, instrumentation, and shutdown."""
    global_before = otel_trace.get_tracer_provider()
    with fake_otlp_exporter() as exporters:
        with clean_agent_env(
            {
                "CAMERA_AGENT_OTEL_ENABLED": "1",
                "CAMERA_AGENT_OTEL_ENDPOINT": "http://localhost:4317",
                "CAMERA_AGENT_OTEL_SERVICE_NAME": "camera-test",
                "CAMERA_AGENT_OTEL_HEADERS": '{"x-trace":"camera"}',
                "CAMERA_AGENT_OTEL_SAMPLE_RATE": "1.0",
                "RELAY_AGENT_OTEL_ENABLED": "1",
                "RELAY_AGENT_OTEL_ENDPOINT": (
                    "https://collector.example.com:4318"
                ),
                "RELAY_AGENT_OTEL_HEADERS": (
                    '{"authorization":"Bearer relay"}'
                ),
                "RELAY_AGENT_OTEL_SAMPLE_RATE": "0.25",
                "RELAY_AGENT_OTEL_INCLUDE_CONTENT": "1",
                "VISION_ORCHESTRATOR_OTEL_ENABLED": "0",
            }
        ):
            camera = AgentTracing.from_env(
                "CAMERA_AGENT", default_service_name="camera-agent"
            )
            relay = AgentTracing.from_env(
                "RELAY_AGENT", default_service_name="relay-agent"
            )
            orchestrator = AgentTracing.from_env(
                "VISION_ORCHESTRATOR",
                default_service_name="vision-orchestrator-agent",
            )
            try:
                check(
                    "independent enablement",
                    camera is not None
                    and relay is not None
                    and orchestrator is None,
                    "camera=on relay=on orchestrator=off",
                )
                if camera is None or relay is None:
                    return

                check(
                    "independent settings",
                    camera.service_name == "camera-test"
                    and relay.service_name == "relay-agent"
                    and camera.settings.sample_rate == 1.0
                    and relay.settings.sample_rate == 0.25
                    and camera.settings.headers == {"x-trace": "camera"}
                    and relay.settings.headers
                    == {"authorization": "Bearer relay"},
                    f"camera={camera.settings} relay={relay.settings}",
                )

                camera_provider = camera.observability.tracer.provider
                relay_provider = relay.observability.tracer.provider
                check(
                    "separate providers",
                    camera_provider is not None
                    and relay_provider is not None
                    and camera_provider is not relay_provider,
                    "each agent gets its own TracerProvider",
                )
                camera_resource = (
                    camera_provider.resource.attributes.get("service.name")
                )
                relay_resource = (
                    relay_provider.resource.attributes.get("service.name")
                )
                check(
                    "provider resources and samplers",
                    camera_resource == "camera-test"
                    and relay_resource == "relay-agent"
                    and camera_provider.sampler.rate == 1.0
                    and relay_provider.sampler.rate == 0.25,
                    f"camera={camera_resource}@{camera_provider.sampler.rate} "
                    f"relay={relay_resource}@{relay_provider.sampler.rate}",
                )

                camera_inst = camera.observability.instrumentation_settings()
                relay_inst = relay.observability.instrumentation_settings()
                check(
                    "pydanticai instrumentation attached",
                    camera_inst is not None
                    and relay_inst is not None
                    and getattr(camera_inst, "include_content", None) is False
                    and getattr(relay_inst, "include_content", None) is True,
                    "instrumentation built; camera include_content=False "
                    "relay include_content=True",
                )
                tracer = camera.observability.tracer
                check(
                    "tracer mode",
                    camera.observability.granularity.level == "standard"
                    and relay.observability.granularity.level == "verbose"
                    and getattr(tracer, "create_spans", None) is False
                    and getattr(tracer, "record_failures", None) is True,
                    "camera granularity=standard relay granularity=verbose "
                    "create_spans=False record_failures=True",
                )

                check(
                    "exporter construction",
                    len(exporters) == 2
                    and exporters[0].kwargs.get("endpoint")
                    == "http://localhost:4317"
                    and exporters[0].kwargs.get("headers")
                    == {"x-trace": "camera"}
                    and exporters[0].kwargs.get("insecure") is True
                    and exporters[1].kwargs.get("endpoint")
                    == "https://collector.example.com:4318"
                    and exporters[1].kwargs.get("headers")
                    == {"authorization": "Bearer relay"}
                    and exporters[1].kwargs.get("insecure") is False,
                    "http uses insecure gRPC; https uses TLS; headers passed",
                )

                span_tracer = camera_provider.get_tracer("live-check")
                with span_tracer.start_as_current_span(
                    "smoke.camera",
                    attributes={"test.kind": "camera"},
                ):
                    pass
                if camera_inst is not None:
                    with camera_inst.tracer.start_as_current_span(
                        "instrumentation.camera"
                    ):
                        pass

                await camera.shutdown()
                await camera.shutdown()
                exported = exporters[0].get_finished_spans()
                count_after_shutdown = len(exported)
                check(
                    "shutdown flushes spans",
                    any(
                        span.name == "smoke.camera"
                        and span.attributes.get("test.kind") == "camera"
                        for span in exported
                    ),
                    f"{count_after_shutdown} span(s) exported on shutdown",
                )
                check(
                    "instrumentation exports to per-agent provider",
                    any(
                        span.name == "instrumentation.camera"
                        for span in exported
                    ),
                    "PydanticAI instrumentation uses the agent provider",
                )
                check(
                    "exported resource service name",
                    any(
                        span.resource.attributes.get("service.name")
                        == "camera-test"
                        for span in exported
                    ),
                    "span carries configured service.name",
                )
                await camera.shutdown()
                check(
                    "shutdown idempotent",
                    len(exporters[0].get_finished_spans())
                    == count_after_shutdown,
                    "repeated shutdown is safe and does not re-export",
                )
                await relay.shutdown()
                check(
                    "provider isolation",
                    len(exporters[1].get_finished_spans()) == 0,
                    "camera spans are not exported by the relay provider",
                )
            finally:
                if camera is not None:
                    await camera.shutdown()
                if relay is not None:
                    await relay.shutdown()
                if orchestrator is not None:
                    await orchestrator.shutdown()

    global_after = otel_trace.get_tracer_provider()
    check(
        "no global provider registration",
        global_before is global_after,
        "per-agent providers stay isolated from the OTel global",
    )


async def main() -> int:
    config_checks()
    await pipeline_checks()
    print()
    if _FAILURES:
        print(f"{len(_FAILURES)} failed: {', '.join(_FAILURES)}")
        return 1
    print("All checks passed.")
    return 0


if __name__ == "__main__":
    sys.exit(asyncio.run(main()))
