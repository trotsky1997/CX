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


## Actual final WSL gate

All 13 final exact independent invocations passed, actual monotonic
4,041,914,758 ns under real process/file observation. The first run had
correctly rejected an explicit --backend cxc on the ordinary metadata
route; that observer used the wrong public invocation. The final fixture
uses the canonical backend-free model command and separately preserves the
actual explicit-backend rejection. The product was unchanged and first
raw receipt is retained.

Actual Bundle inspection read one real descriptor, 11,462 bytes,
416 JSON nodes, maximum depth5, 34 observed components, two package
requirements and one directory entry. The three actual Debug, Release
and relocated-Debug resolutions each opened five explicit descriptors
(15,149 bytes, 556 JSON nodes, depth6, 42 observed components,
eight configuration overrides, two package requirements and five directory
entries); explicit search work was all zero. The incompatible target and
version candidates did not become selected. Real compatible Common
1.2.0 was chosen, with total 35 selected normalized components,
35 deduplicated definitions, three include paths and one actual
configuration-specific link-only archive location in metadata; no
private compile usage crossed that link-only edge. Actual resolver
work was 35 selection builds/65 reuses, five platform evaluations/94
reuses, 97 reference visits/96 dependency edges in each resolution.
There is no cross-invocation cache or speculative savings claim. Actual
observed Debug/Release/relocated resolution elapsed was
366,783,766 / 207,172,090 / 222,278,829 ns, respectively.

The real relocatable export wrote 11,462 bytes from 11,462 bytes of
authored input, 34 declared components; actual inspect readback from the
second prefix and resolution expanded that new Bundle prefix, with
external authored dependency prefixes unchanged. Export actual elapsed
285,812,635 ns, relocated inspection 156,154,490 ns. Unknown optional type
inspection actually observed one descriptor 11,522 bytes, 418 JSON
nodes/depth5, 35 seen components, one ignored; it did not produce a
selectable unknown component.

Six actual refusals returned 1: component-not-found for future,
configuration-not-found for Nonexistent, actual cycle
Bundle:api@Debug -> Bundle:branch00@Debug -> Bundle:api@Debug,
cps-missing-package for unsupplied Common, explicit compiler backend
selection prohibited with actual zero descriptor opens, and
invalid_component missing artifact location for the unselected component
on export. The prior valid exported descriptor bytes remained unchanged;
link-only declared archives were not materialized. Actual isolated
ambient path poisoning was ignored, not a source of package discovery.

Aggregate per-PID audit observed exactly 13 CX processes (seven successes
and six refusals), 37 successful actual descriptor open events, 679,519
trace bytes, openat 346, read 334, newfstatat 78, getdents64 70,
readlink 9, connect 0, statx 0. No CXC, compiler, SDK/artifact payload
read, foreign executable, installation, target execution or IP connect.
These are actual directed model/selection work and observation, not
wall-time benchmark comparisons or broader consumption claims.

