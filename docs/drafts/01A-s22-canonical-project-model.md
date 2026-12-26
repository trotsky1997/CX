# S22 — Canonical bounded manifest and workspace model

This stage operates on actual CX project configuration (S21 CXC compiler remains unchanged). The canonical command is **cx project config --check --json**, optionally with --workspace and -C / --manifest-path, or a specific -p/--package selector. Native default safety and compiler provenance remain independent obligations. No registry resolution, package graph/lock materialization or scheduling is added here.

## Authored model and bounded reads

The existing project model remains the implementation: [package], [workspace] and [workspace.members], relative project paths, fragments named cx.<name>.toml, existing target/feature/conditional overlays and native source selection. The nearest actual package and the actual enclosing workspace root are distinguished. A malformed present manifest or linked manifest rejects rather than accidentally selecting a different ancestor. Explicit member names are unique; existing relative member paths require real ordinary directories with actual cx.toml. Actual source aliases retain their source-material semantics (missing dependency sources are still not resolved here). Duplicate directory identity is detected by canonical path and stable OS object identity, not a per-pair filesystem scan or content hash. POSIX dev/inode and Windows volume/file index use the actual operating-system identity. Only Linux WSL current execution is claimed; Windows implementation is not described as tested.

One command has an aggregate budget of 256 actual ancestor probes, at most 128 physical manifest file reads, 32 MiB manifest bytes, 262144 actual TOML conversion/location node visits and 4096 workspace aliases. Directory entries for fragment discovery and explicit pattern traversal each have a 65536 aggregate limit. The existing parser's own nested-value bound and 96-node-depth conversion bound remain. File bytes are read from a bounded ordinary non-link file handle, not an unchecked read after size preflight. A concurrent growth beyond the aggregate byte limit can consume at most one extra refusal sentinel byte, counted on the rejected report. No persistent manifest cache. The nearest already parsed member is reused, and a read-only initial model snapshot reuses physical authored fragments during the same command; the snapshot is disabled before actions that may modify the project. No stale previous invocation data is trusted.

The actual config-check JSON includes a **work** object: ancestorProbes, manifestReads (merged folder reads), manifestFiles (physical file observations including any actual diagnostic reread), manifestBytes, manifestNodes (actual visited TOML conversion/location nodes), manifestReuses, packageEvaluations, packageCacheHits, workspaceAliases, aliasIdentityChecks, manifestDirectoryEntries, patternDirectories, patternEntries, patternCompiles, patternMatches and elapsedNs measured inside this command. No claim that a merge read equals a physical fragment read. Counts on invalid input expose actual bounded partial work. Workspace paths are canonicalized, and explicit source patterns remain relative to the existing project root.

## Explicit configuration patterns

The existing literal and glob semantics remain. Structured regex configuration uses only the existing actual bounded LinearRegex engine (default or explicit engine=linear), with full/search mode and existing supported flags. The unbounded ECMAScript config engine is no longer an option; a request to use it fails explicitly. LinearRegex is the already implemented byte-oriented bounded subset; unsupported backreferences/lookarounds are not silently interpreted, and actual regex-internal offset plus TOML field and source location is retained separately. Each match uses its existing genuine step limit. The model counts real compile and match attempts, additionally limits aggregate matching/entry work, and reserves an upper bound derived from the actual existing state cap and path length (patternStepBudgetReserved, NOT executed step count, at most 2 billion reserved steps per command). No new Core regex engine or generic regex language implementation is claimed. Ordinary exact source lists do not trigger recursive pattern discovery.

Existing root/member selection, configuration overlays, native project build/check/test/run, real SDK proof and explicit ordinary module routes remain separate concerns. This stage does not materialize a dependency resolver, trusted lock by assertion, package registry, CMake integration or general future editing protocols.

## Evidence

The direct production parser unit exercises actual TOML projection, nested operation scope, duplicate syntax failure, aggregate conversion-node and file/probe cap; independent real CX workspace/load/pattern and actual Native user application workloads follow the single source-built host execution. Actual timings and file/parse counters will be appended after the sole real WSL build and tests.

The standalone model/parser unit ran against the changed production TOML parser:
4/4 checks passed; compilation 7.710770402 s. The three independent canonical
CLI routing/manifest/destination units also passed. These are actual individual
checks, not a replacement for the shared installed-SDK integration run.


### S22 final actual measured receipt

Final actual model/TOML unit4/4 and optional rule5/5; actual whole64 members: identity/evals64,65 reads/67 files/15017B/969 nodes/133 entries, actual591.278ms. Nearest selected reads2/files4/reuse1/ancestor3 actual328.542ms; genuine optional-exclude fix original include-only pattern17/read18/files18/3658B/250nodes/20dirs/56entries/1 compile/19 attempts/190000 reserved (not actual executed) actual201.525ms. All six real joint gates passed, actual initial59 actions101.421s and correction3/3 14.335s; bounded negative including 129 fragment cap.
