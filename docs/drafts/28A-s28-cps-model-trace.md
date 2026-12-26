# 28A S28 CPS independent metadata model and selection trace

Scope: actual explicit local CPS 0.15 model parse, normalized metadata
selection, dependency usage and relocatable export/readback. No package
installation, binary consumer, tool invocation, runtime staging, host SDK
discovery or external package download is claimed. Model artifact locations
are declared metadata, not fabricated installed libraries.

The independent actual fixture tests/cx_s28_native_cps_model_trace_cli.py
authors a local Bundle descriptor with 32 reachable branches, one root
component and one unselected component. Every branch has a full requirement
on the same Common component and link-only requirement on Support. Explicit
Common candidates include one incompatible target and one incompatible
version before the genuinely compatible 1.2.0 descriptor. Debug and Release
are actual separate configuration choices, not speed baselines. The
selected closure contains 35 real package/component/configuration identities,
with requester-before-dependency ordering, deduplicated shared includes and
definitions, configuration-specific compile and archive metadata, and
Support's link-only usage contributes no private compiler definitions or
include paths. Unselected components are absent from the real usage.
The declared archive location is intentionally absent and never opened:
this stage describes its metadata, not an installed or linked artifact.

An actual export writes the authored relocatable declaration at a second
explicit prefix. Readback and real resolution from that descriptor expand
the Bundle paths at its new prefix without rewriting its underlying
@prefix@ metadata, while separately supplied dependency descriptors
retain their actual own prefixes. Invalid export preserves the previously
accepted descriptor output, not a partial replacement. Controlled unknown
component type ignores unsupported data and refuses selection, unknown
configuration, a real component cycle, and missing explicit package
requirements must reject. The explicit-only resolver cannot consult the
ambient CPS_PATH/CPS_PREFIX_PATH sent by the fixture or search unrelated
host SDK/dependencies. No invalid artifact is produced or executed.

Each real invocation is observed with per-PID strace. The only successful
executable allowed is the current CX itself; no foreign compiler, linker,
tool/SDK/network operation is allowed. Record actual descriptor byte
extent, physical file attempts, producer parse/normalization/selection
counts, usage and metadata output, monotonic elapsed. Repeated shared
requirements are exercised as genuine work. No unrelated baseline,
manual hash, speculative optimization, or claim of full CPS distribution
compatibility.

Primary sources: official CPS v0.15 package schema
(https://cps-org.github.io/cps/schema.html), component specification
(https://cps-org.github.io/cps/components.html), configuration behavior
(https://cps-org.github.io/cps/configurations.html), and relocatable search
(https://cps-org.github.io/cps/searching.html). The local explicit native
scope intentionally refuses implicit ambient search; it claims only the
tested supported metadata contract, not all standardized package searching.

