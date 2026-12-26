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
Actual results await the one shared CXC/CX builds.

References: C++ include processing
https://eel.is/c++draft/cpp.include and GNU Make dependency concepts
https://www.gnu.org/software/make/manual/html_node/Automatic-Prerequisites.html .
