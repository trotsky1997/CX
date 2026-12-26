# S23 — Bounded local dependency selection and selected graph

Current scope is offline resolution and a package action graph, not package
execution or S24 scheduling. The existing resolver remains the producer:
local workspace and explicit source aliases, distinct host and target link
domains, root features and dev scope, exact and caret x.y.z versions, and
the existing authored native CX index/cache. Explicit index selection
does not pre-parse a candidate index and silently fall back to a different
registry. No new network, external compiler, package-tool execution or
manual source-digest verification. Existing product source integrity checks
are retained unchanged.

## Actual selected context and work

Each requested target gets a fresh Project copy and Resolver; existing
Project::package context keys include alias, platform, C++ edition,
experiment, feature choices and consumer. A request reuses an existing
evaluated package only in this exact context. The resolver records actual
configuration requests and reuses (including a pre-existing mounted
semantic model), gathered nodes/reuses/edges, visited nodes/reuses and
examined edges. It retains exact selected dependency records from each
source alias/request and actual resolved child: dependency/private/dev/tool
role, source and provider node IDs, request, selected version. No reconstructed
default workspace edge or future scheduler action is asserted. Incomplete
source plans remain blocked, not executable.

The existing deterministic retained-pin-first solver checks current
constraints, then considers actual ordered non-yanked index releases from
highest to lowest and backtracks on incompatible transitive metadata. The
actual selected source must agree with its declared identity/interface and
constraints. Exact and caret versions use three unsigned 32-bit components,
no leading zero, missing/extra component, prerelease or invalid range.
Caret 0.x follows the existing narrower major/minor semantics; unknown
constraint forms reject instead of guessing. The locked graph/context
validator is independent, and prior pin metadata is not permission to
execute anything.

Actual resolverWork counters are per target/selected context, with actual
monotonic elapsedNs. Gather/visit nodes and selected bindings are capped
4096; examined gather/visit/selected edge and generated constraint
occurrences 65536 each; recursive depth 128. Solve calls and candidate
attempts each capped 16384; actual examined binding and constraint checks
each 1048576; actual copied constraint occurrences 2097152. Constraint
copies count stored occurrences actually copied when exploring a branch,
not estimated memory consumption. Budget refusal cannot yield a usable
package graph or lock. Source traversal, selection and lock write are
separate operations; no non-selected package is scheduled or compiled.

Native index reads count separate actual structural work: indexReads,
indexBytes, indexReleaseChecks, indexDependencyChecks, indexBindingChecks,
indexWalkVisits. Existing full index format/release ordering/identity/
dependency metadata validation is retained before solving; its structural
visit is not selected graph expansion. Index input remains capped 32 MiB
(actual stream bounded, not only preflight size); releases 65536,
dependency records 262144, binding comparisons 1048576, validation
recursion depth 128. One selected context reads the native index once when
needed. A complete frozen metadata-only pin solution may need zero index
reads; each fresh invocation rechecks the actual selected source/context,
not a claim of cross-invocation index cache.

Evidence: direct production version/budget unit and actual independent
local diamond, multi-version authored index backtracking and a locked
context fixture. Final observations will follow the one shared actual
CX build from S22.

Actual focused direct production header unit passed 20/20 (WSL g++-15, compile 3.96 s, rc0). No resolver production TU compilation was duplicated. The first shell harness failed on output redirection before invoking the compiler; the corrected actual unit receipt is retained.
