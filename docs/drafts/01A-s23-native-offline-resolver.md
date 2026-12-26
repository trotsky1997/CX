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
context fixture. The final actual WSL observations are recorded below.

Actual focused direct production header unit passed 20/20 (WSL g++-15, compile 3.96 s, rc0). No resolver production TU compilation was duplicated. The first shell harness failed on output redirection before invoking the compiler; the corrected actual unit receipt is retained.

The first actual shared WSL build completed all 453 actions in 479.606 s. Two real graph consumers initially refused a legal host dependency declaration with the old generic module-generator error: a Native source set with only build-dependencies and no generate actions was conflated with a mixed module generator. The minimal correction keeps Native + nonempty generate rejected in Project::package, enables the declared host edge for package-only graph/lock/source operations, and independently refuses Native tool effects on every non-package-only resolver action before executing anything. Existing compiler_for Native tool/dependency restrictions remain. The local index add route also explicitly forces offline selection; its canonical CLI has no --offline flag, and the first test request with that flag correctly rejected. Retained first observations, unchanged real graph fixture and audited authored local index fixture distinguish declaration from execution.


## Final actual measured evidence

The exact first normal source build was 453/453 actions in 479.606492306 s
(link 9.161 s). The required correction rebuilt project.cpp, plan.cpp and
index.cpp, then linked: 4/4 actions in 16.148228879 s (link 8.992 s).
No other producer rebuild or CXC invocation was made for this graph-only
milestone. Final actual outer gates passed: local offline graph 2.428784325 s,
selected lock transaction 0.437764481 s, independent authored index audit
6.059985990 s, and action graph 1.103000818 s.

The actual local source diamond selected 4 production nodes / 4 edges,
or 5 development nodes / 5 edges. The two actual configurations requested
8/10 evaluations and reused 4/5; both showed one gathered-node reuse and
one visited-node reuse, 2 actual version checks, one empty-needs solve,
depth 3, and zero index reads, candidate checks, constraint copies,
backtracks or native-index mounts. The genuine package-only production and
dev lock keys were linux-x64/app/-/default/native-strict, and the same
key with /dev. The why result returned both actual paths app→left→core
and app→right→core. The 22 real CX invocations observed no compiler,
linker, target execution or network. Seven controlled refusals and six
restored selected graph observations preserved prior lock bytes. Inner
fixture elapsed 2.346275528 s.

The independent actual local authored index contained six real releases
and three dependency records. Its base graph selected 29 nodes / 77 edges,
including core 1.2 / adapter 1.0 / addon 1.0, with one actual 3087-byte index read, six release
checks, three dependency checks, and nine structural index visits. Actual
candidate attempts 6, backtracks 3, solve calls 7, binding examinations 21,
constraint checks 271, constraint copies 164 and constraint occurrences 31.
Configuration requests/reuses 55/26, gathered nodes/edges/reuses 26/75/23,
visited nodes/edges/reuses 29/77/49, mounts/reuses 3/26, maximum depth 4;
resolver elapsed 249182258 ns. Structural visits are not selected graph
expansion. The separate frozen base context preserved the exact 29-node,
77-edge closure with zero index reads/bytes, three candidate attempts,
zero backtracks, four solve calls, twelve binding examinations, 163
constraint checks, 82 actual copied constraint occurrences and 29
constraint occurrences; actual locked tree 228298937 ns and sync
250944703 ns. Its separate enabled feature context selected 30 nodes /
78 edges, with 57 configuration requests / 27 reuses and 27 gathered
nodes / 76 gather edges. Locked feature tree used zero index reads and
backtracks, three candidate attempts and four solves; 241087868 ns.
This is one observation of each required path, not a controlled timing
benchmark or a cross-invocation cache claim.

The real incompatible candidate graph was blocked with ten candidate
attempts, five backtracks, six solve calls, 187 constraint checks and one
index read; no selected package nodes or edges or graph execution were
published. The actual five-node/four-edge role graph selected declaration
roles, with 10 configuration requests / 5 reuses, one solve, zero index
reads, candidate checks and backtracks. The distinct Native host
declaration is valid for package-only planning; the actual execution
request and explicit module-generator combination refuse. S24 scheduling,
arbitrary external providers and execution of package code remain outside
this scope.
