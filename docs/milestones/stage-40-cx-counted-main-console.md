# S40 CP32 actual CX main counted console and source dependency reduction

Actual CP31 original CX main stops src/cx.hpp:4:2 iostream,
2.854530225 s Native compile /3.021165658 s outer; no object/link.
cx.hpp only imported stream globals for two using declarations,
not an actual stream field/API. Main had 19 actual std::cout/cerr
sites: version, help/catalog, JSON, diagnostic and error strings,
char separators, no numeric manipulation/input. Migrate these
exact calls to the same explicit counted byte/fragment semantics:
actual selected Native OutputStream free API (opaque borrowed
identity and sticky failure) vs real maintenance FILE write/flush,
no generic std::iostream ABI or host fallback in selected Native.
No formatting/input or fake stream overload. Preserve exact
stdout/stderr event bytes, condition/order and prior nonzero error
codes; normal successful output becomes nonzero on actual
write/flush failure and subsequent fragments stop. Independent
borrowed output handle is not closed by Writer.

Remove public cx.hpp iostream and using aliases and actual
maintenance forced iostream PCH item. Exact source inventory
masked comments, quoted/raw strings and character literals (local
ast-grep unavailable); explicit remaining real stream owners kept
with their actual std:: qualification and explicit include,
not compatibility aliases. 602 actual owner TUs inventoried,
574 unqualified references migrated, 1177 preexisting qualified
references, 82 direct includes added. Real editor/DAP/IPC,
digest and logging stream signatures stay actual; declaration-only
digest directly includes iosfwd. Existing actual more complex
stream operations in other owning source files remain outside
this change. No blanket IO off, no fake general stream support.

Native actual new header-only output wrapper fixture uses actual
existing output/stdio runtime, verifies embedded NUL/UTF8,
separate stdout/stderr/file bytes, real read-only borrowed FILE
and invalid-input sticky failure with no stale output. Distinct
maintenance fixture uses real FILE and identical byte contract.
Actual changed main and representative real stream-owning TU
compile in actual configured maintenance flags without PCH;
record physical outputs rather than a full unrelated rebuild.
Original Native main once on matching source/SDK for real new
frontier, no full Native bootstrap claim. Evidence pending.

Actual CP32 first Native direct PASS, raw console-bytes-native.
Compile1.029365085 s / 24872 B object / 35 accepted complete
actual input identities including real installed output API and
concrete borrowed test provider. Internal link .267858436 s,
13 objects/533 relocations/32928 B image, EH1, selected output
archive decoded1/selected1, target42 .060047250 s. Actual exact
stdout14 B, stderr10 B, owned output9 B, read-only input unchanged,
invalid-input output empty and both sticky failure controls
succeed. Physical trace ten writes, three opens and closes,
four maps and unmaps. The host actual source fixture compiled/
linked .537193913 s / 30504 B executable, target42 .118253616 s
same exact bytes/control behavior; raw console-bytes-maintenance.
Host trace five writes, eight opens/closes, 22 mmap including
ordinary process runtime startup, not an allocator-level count.
No inferred cross-platform speed ratio, no prior output tests or
PCH repeated. Actual changed main and representative owning TU
maintenance compile evidence pending.

Actual current canonical maintenance owning TUs both compiled
without PCH: actual original src/main.cpp 9.074575804 s rc0,
2894944 B object; actual src/diagnostic_view.cpp 3.991084894 s
rc0, 1145520 B object. Raw console-owners-maintenance, exact
configured Ninja compile commands retained, only removed
forced -include cmake_pch.hxx and used current canonical path
and distinct task-owned object/dependency destinations.
Actual main carries changed counted console; representative
owner retains real std::osyncstream(std::cerr) with its owned
<iostream> include. No full maintenance link, no PCH rebuild,
no hidden actual product or Native Strict claim. Other remaining
explicit stream paths retain their own true dependencies.

Actual original CX Native main on matching selected runtime
crossed the previous iostream dependency into cx.hpp:6:2
#include <set>, include chain cps.hpp:3/cps_model_cli.hpp:3/
main.cpp:1. Actual compile rc1 2.573499436 s, no object/link/
target; raw cx-entry-selected-g1-cp32-console. This is genuine
dependency-frontier advancement, not successful whole source
or Native Strict self-bootstrap. The remaining set and actual
stream APIs require separately truthful scope decisions.
