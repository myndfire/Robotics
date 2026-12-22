"""Host-side OpenTelemetry tracing for agents.

Use :meth:`AgentTracing.from_env` with an agent's environment prefix, for
example ``CAMERA_AGENT``, and attach the resulting ``observability`` stack to a
``ManagedAgent``.
"""

from agent_observability.config import OtelSettings
from agent_observability.tracing import AgentTracing

__all__ = [
    "AgentTracing",
    "OtelSettings",
]
