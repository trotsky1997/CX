# S36 · Native async and local networking

Current unique stage. Dependency S35. S37+ frozen. Native-first, strict-safe-first, efficiency-first.
- [x] CXC actual Linux x64 Native bounded readiness/wait/transport ABI, explicit local loopback only, deadline/ownership/cancellation; optional explicit SDK component and physical runtime archive.
- [x] CX bounded event loop, queue/backpressure and cancellation/ownership, measurable actual operation counts.
- [x] CX task-owned loopback transport with bounded messages, partial transfer, deadline, connection/descriptor closure and error propagation. No arbitrary external targets.
- [x] CX bounded local HTTP request/response parsing, serialization and actual integration, precise malformed/oversize and timeout handling.
- [x] Independent actual local end-to-end event/transport/HTTP workload with queue backpressure, cancellation, resource closure, Native and precise supported/unsupported Strict proof.
- [x] Shared candidate production and dogfood compile/test; measured docs, raw evidence; both PRs, prereleases and milestones once all four gates pass.

All local network tests exclusively task-owned loopback, no public or external service, no shell/PATH fallback, no foreign frontend. Strict unknown external effects reject precisely, no fabricated proof or silent fallback. Source + units/real instrumentation + measured draft ready before actual concentrated builds. No manual hash verification, cross review, GitHub Actions, unrelated baseline or S37 work.

Actual joint evidence: [receipt](stage-36-async-network-joint-receipt.md). Real bounded local ordinary Native scope; unknown external Strict precisely rejected. All prior failed receipts preserved.
