# S26 Native TU cache trust and transaction

The incremental path is restricted to the current explicit ordinary
Native workspace graph and ordinary importer routes. Default Strict
compilation stays fresh. A module provider is reusable only from its
previous actual accepted paired provider/Strict proof, with exact
current compiler/options/source/dependency context and physical
product/proof bytes checked. Ordinary importer bodies remain unproved.
No external cache/receipt or Hosted fallback is accepted.

The actual CXC TU dependency report describes source, language, target,
raw file bytes captured by the frontend (device/inode, extent, SHA-256
content identity) and actual include candidate probes. Source identity,
recorded digest and selected successful inputs are not inferred from
mtime, filename text, or a source scan. Unknown, volatile, embed,
incomplete or over-budget observations cannot create reusable cache
entries. Same bytes with changed mtime remain reusable; actual same
size/time source/header changes invalidate. Earlier failed candidates
are recorded so a newly present higher-priority include invalidates.
The local validator bounds recorded paths (4096), report/path text and
actual content work. Inputs must remain within the actual project or
selected SDK root; physical symlink/nonregular/unknown path states
refuse reuse. The required content identity reads are part of the
actual product cache implementation, not extra manual hash checks.
Linux file identity is read through a pinned regular fd, including
stability during the read. No identity is inferred from timestamps
across invocations.

Each receipt is a bounded, duplicate-key-rejecting local document keyed
by exact toolchain/selection/context. A TU's stored observation must
agree with its actual prior dependency report (or the exact unit of a
real batch receipt) and its exact published generation object. The
object/proof/report artifact content and physical path are checked
against the prior successful record; cached outputs cannot point
outside the named generated artifact parent. Link reuse independently
compares ordered actual object content, selected runtime input, and the
real prior accepted Native linker/image proof. A malformed/missing,
corrupted/mismatched or non-cacheable record never grants a hit.
Within this workspace-local trust boundary this is not an authenticator
against a hostile process that deliberately forges both receipt and
artifact with the same account privileges.

All fresh actions remain in the existing private generation. Before
publication the executor checks current observed input/link state;
the atomic cache receipt is saved only after the whole current
generation succeeds, so a failed action cannot overwrite previous
successful cache or execute stale output. No-op hits keep the prior
generation. Cache work reports actual match attempts/hits, bounded input
and output content observations, prior absent path probes, dependency
proof reads, record attempts and actual receipt writes/unchanged saves.
Read byte counters count completed observations; they are not simulated
compiler work or a speed baseline. No remote cache, future invalidation scheduler or SDK
expansion is added.

Direct unit tests/native_incremental_cache.cpp uses controlled local
receipt/dependency model shapes and actual physical file identities,
not synthetic compiler-safety proof; its ELF object input is an actual
production object copied into the unit's owned directory.
Independent actual tests/s26_native_incremental_trust_cli.py compiles
a small actual local Native app/library, exercises cold/no-change,
same-size/time changes, include shadow addition/removal, corrupted
object/sidecar/receipt, symlinked receipt, actual compile failure,
and recovery with prior successful receipt/generation preserved.
The one shared CXC/CX builds and actual independent CLI acceptance completed.

References: C++ include processing
https://eel.is/c++draft/cpp.include and GNU Make dependency concepts
https://www.gnu.org/software/make/manual/html_node/Automatic-Prerequisites.html .


## Measured acceptance

The independent actual native cache-trust CLI passed all 17 observations
in 1.198057998 s (real runner exit zero). Cold compilation: 2 actual
translation units and 1 real link, run42, one receipt write. Unchanged
warm and same-bytes mtime-only edit: 0 compiles, 2 reused units, 0 links,
3 cache hits and no receipt rewrite. Same-size/time app source edit:
1 compile, 1 reused unit, 1 link, run43; restoration returns42.
Same-size/time relevant header change: 1 compile/link, the unrelated
app object reused, run41. A newly present earlier include candidate
caused 1 compile/link and run43; removing it correctly returned41.
Restoring the header returned42. Candidate and input work counters
were observed, not inferred: warm 11 input read attempts and 6 absent
candidate probes; actual higher-priority shadow 13 and 5.

Actual corrupted owned object and corrupted physical dependency
sidecar each caused 1 real TU compilation, 1 unchanged TU reuse, and
0 unnecessary links because the newly produced object content matched
the already accepted executable's ordered input identity; both ran42.
Malformed receipt caused 2 real recompiles and 1 link, no cache hits.
A receipt symlink was not followed/replaced, caused 2 recompiles and
1 link, no receipt write, and left the owned outside marker unchanged.
Restoring the genuine receipt gave 0 compiles/links. Actual compiler
failure returned1 without a new or pending generation and without
changing prior executable or receipt bytes. Restoring the source ran42
with 0 compiles/links and the same accepted prior generation.

The first actual direct unit compiled/linked but refused its synthetic
model at the initial shape check: its in-memory C++ probe count was a
signed integer literal, while the genuine CXC JSON wire report parses
this positive count as unsigned. The unit fixture was corrected to
construct precisely the actual unsigned count. The physical proof and
production validator remain unchanged. First failure is retained.


The corrected direct-only unit then compiled and linked to the same
actual configured production objects and ran with an actual copied
path_conversion ELF object: 32/32 checks passed, compile rc0
5.382274987 s, link rc0 10.101106287 s, run rc0 29.063333 ms.
No production rebuild followed the test-fixture correction. The other
three actual integrated current graphs also returned zero (increment
11.409140652 s, independent32.253935023 s, incremental-cli
4.364493275 s); these are observed runner wall times, not a baseline.
