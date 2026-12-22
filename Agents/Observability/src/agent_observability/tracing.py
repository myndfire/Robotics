"""Build a per-agent, traces-only OpenTelemetry stack.

Each agent gets its own ``TracerProvider`` and OTLP gRPC exporter. No global
providers are registered, so several agents in one process (for example the
orchestrator plus its in-process camera and relay specialists) can have
independent endpoints, service names, headers, and sampling.
"""

from __future__ import annotations

from agent_harness import Observability
from agent_harness.tracing import OTELTracer
from opentelemetry.exporter.otlp.proto.grpc.trace_exporter import OTLPSpanExporter
from opentelemetry.sdk.resources import Resource
from opentelemetry.sdk.trace import TracerProvider
from opentelemetry.sdk.trace.export import BatchSpanProcessor
from opentelemetry.sdk.trace.sampling import TraceIdRatioBased

from agent_observability.config import OtelSettings


def _build_provider(settings: OtelSettings) -> TracerProvider:
    """Create an isolated TracerProvider with a batched OTLP gRPC exporter."""
    resource = Resource.create({"service.name": settings.service_name})
    provider = TracerProvider(
        resource=resource,
        sampler=TraceIdRatioBased(settings.sample_rate),
    )
    exporter = OTLPSpanExporter(
        endpoint=settings.endpoint,
        headers=settings.headers or None,
        insecure=settings.endpoint.startswith("http://"),
    )
    provider.add_span_processor(BatchSpanProcessor(exporter))
    return provider


class AgentTracing:
    """One agent's trace provider and the observability stack that uses it."""

    def __init__(self, settings: OtelSettings, observability: Observability) -> None:
        self.settings = settings
        self.observability = observability
        self._closed = False

    @property
    def service_name(self) -> str:
        """OTel service name this agent exports under."""
        return self.settings.service_name

    @classmethod
    def from_env(
        cls,
        prefix: str,
        *,
        default_service_name: str,
    ) -> "AgentTracing | None":
        """Build tracing from ``<PREFIX>_OTEL_*``; return None when disabled."""
        settings = OtelSettings.from_env(
            prefix, default_service_name=default_service_name
        )
        if not settings.enabled:
            return None

        provider = _build_provider(settings)
        tracer = OTELTracer(
            provider,
            settings.service_name,
            create_spans=False,
            record_failures=True,
        )
        observability = Observability(
            tracer=tracer,
            service_name=settings.service_name,
            granularity="verbose" if settings.include_content else "standard",
        )
        # Let Observability.shutdown() flush and close our provider.
        observability.own_providers(provider)
        return cls(settings=settings, observability=observability)

    async def shutdown(self) -> None:
        """Flush pending spans and shut down the provider (idempotent)."""
        if self._closed:
            return
        self._closed = True
        await self.observability.shutdown()
