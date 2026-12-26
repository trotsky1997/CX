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

Actual final shared CX run pending.

Reproduce:
    python3 tests/s24_native_dag_unit.py
    python3 tests/s24_native_dag_cli.py --cx ACTUAL_CX --cxc ACTUAL_INSTALLED_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Primary object observation reference: System V ABI ELF documentation,
https://gabi.xinuos.com/elf/
