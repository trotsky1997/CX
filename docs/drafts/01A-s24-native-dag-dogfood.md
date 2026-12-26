# S24 actual local Native package DAG dogfood (draft)

The independent task-owned workspace contains one executable app and three
static source-package dependencies. Both left and right depend on core
(right privately); the app depends on both. The unrelated workspace
member contains an unconditional compilation error and is never selected.
Every selected package has an actual C++26 translation unit. Core returns
different scalar values from actual arguments; left forwards the argument
and right selects the opposite call. App checks all four distinct results
across package boundaries (19/17 and 17/19) before returning 42. No
duplicate source, linked symbol stub, fake header or archive is involved.
The current ordinary-native contract uses actual object sets, not archives.

The explicit canonical offline `cx build/run --mode ordinary-native
-p app --locked -j 2` route uses a genuine package-only lock. The expected
five actions are core, the two parallel sibling product actions, app,
and the final internal Native link. Dependency order is verified from
the actual resolver graph and scheduler receipt, where action states,
ordinal/time information, actual ready pushes/pops, worker budget and
peak active actions are retained. Independently observe the actual
CXC child exec/exit timestamps with strace -ff -ttt, require overlapping
left/right compilation intervals and no more than two active compilers.
No synthetic compiler delay, thread sleep or separate baseline. The
actual four object inputs must be unique, every cross-package C-call
relocation must refer to the correct actual object symbol and the
genuine internal linked ET_EXEC must run the witness to 42.

Default Strict must reject this dependency DAG rather than silently
select ordinary Native. Cross-package source body proof is not inferred
from independent ordinary objects. The fixture is explicitly ordinary
Native; it retains prior Strict contracts elsewhere. The actual task-owned
core source and a sibling source each are changed to an unresolved
function; failure must stop successors, never invoke linker or an old
executable, leave existing accepted generation bytes unchanged, and
clean the failed private generation. A stale selected package lock
must reject before compile. Restore the genuine source and re-run the
same path after each refusal, checking actual target exit42.
The fixture verifies real diagnostics, no fresh/old executable reuse,
actual Native compiler and linker only, no internet connection attempts,
and no unrelated package work. This is current S24 package scheduling,
not S25 module merge or incrementality/caching.

Pure observation units cover process overlap/ordering, failure
cancellation, and actual receipt topology gates using inert metadata
only. Real elapsed time is retained per workflow action, not a
comparative performance benchmark.

Actual final independent shared-artifact run exited 0. Both initial
build and run reported five planned/succeeded actions, five dependency
edges, two requested/effective workers, two worker loops, peak active
two, five starts/ready pushes/ready pops, zero failed/skipped actions.
The compiler process audit independently recorded peak two. The
first build's left/right child intervals overlapped for 30.467 ms;
the run's siblings overlapped for 33.526 ms. Both followed the
completed core child and finished before app compilation; link
followed all four unique actual input objects. Scheduler elapsed
249186 us and 246089 us respectively, not baseline comparisons.

Observed object sizes core 848, left 976, right 1024 and app 1176
bytes. Actual .text direct E8 relocations (type 4, addend -4)
left->core offset 2; right->core offsets 12,24;
app->left offsets 7,32; app->right offsets 57,82. The original
observer correctly required actual direct-call relocations but
incorrectly inherited a two-call minimum for left's one authored
call. The test-only final correction requires exact 1/2/2/2
distinct calls, preserving the historical default minimum and
all symbol/bounds checks. The same actual production binary then
passed. Actual accepted Native link proof covered five objects
(four selected sources plus runtime core), 17 relocations,
375 text bytes, SDK archive two decoded and zero selected members.
Read-only image observation found x86-64 ET_EXEC 4096 bytes,
entry 4194752. Actual target exits 42.

Default Strict failed before any compile with compiler diagnostic
'native CXC currently supports selected local source-only project targets';
there was no ordinary fallback. Core and left changed sources
both failed with actual 'undeclared function name' at line 1,
column 56. Core started one/failed one/skipped four; left
started three/succeeded two/failed one/skipped two, with right
finishing and neither app nor link starting. Stale lock failed
with locked, missing or stale package configuration for linux-x64,
before compile. All four refusals left earlier accepted generation
bytes and lock unchanged; no fresh product survived, no link or
stale target executed, and each same-path recovery returned 42.

Actual workflow counted 28 Native compiler executions (26 accepted
and two rejected), six internal links, five actual target executions,
18 driver queries, no Internet connection attempt or external compiler
fallback. The whole runner measured 4.42700749495998 seconds internally
and 4.493131495 seconds externally. Pure observation units passed 3/3.
No S25 incrementality or cross-package Strict claim is made.

Reproduce:
    python3 tests/s24_native_dag_unit.py
    python3 tests/s24_native_dag_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary object observation reference: System V ABI ELF documentation,
https://gabi.xinuos.com/elf/
