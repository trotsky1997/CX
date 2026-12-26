# 01A S26 independent Native translation unit reuse trace

Scope: actual Linux x64 Native source-only ordinary package DAG, explicit
ordinary-native and offline, with one selected application. Incremental
reuse is not a new Strict safety proof. A unit can only be reused when its
actual relevant source/header inputs, compiler and applicable command
context match the committed valid product; failed work cannot publish the
candidate or run old output as if it succeeded. A link may be reused only
when the exact real selected object inputs and link context permit it.
No external/downstream cache trust or package execution is implied.

The independent trace tests/cx_s26_native_incremental_trace_cli.py creates
a task-owned workspace with two selected packages, eight separate C++ TUs,
and one unselected intentionally invalid member. Four actual units include
the shared header and four do not. It observes a cold build and real run42,
unchanged and unrelated-header updates with zero actual compilations or
links, a same-size/same-mtime single source edit (only that unit and actual
relink, executable returns 43), and similarly changed actual shared header
(four actual implicated units and relink, executable returns 47). It also observes a
newly present optional header (only one actual earlier failed include probe
becomes valid; one TU and real relink, executable returns 48). The
source mutation helpers preserve file sizes and nanosecond modification
timestamps while changing bytes; no manual hash computation/check occurs.
The program consumes all actual functions, so the runtime witnesses are
semantic, not simply object existence. An invalid changed source must
compile/reject without publishing, linking or executing stale output; the
prior valid published artifact bytes remain intact. The repaired changed
source then builds only the affected TU and a real link returning 49.
Default Strict does not acquire a false proof from Ordinary cached products.
A final unchanged run proves that failed work did not pollute reuse.

Every public invocation is audited by real per-PID strace; observe actual
Native compiler execs, exact source inputs, link object names, target
exit and process intervals. No foreign compiler/linker, external command
or IP connection is admissible. Producer cache counts, actual physical
files, bytes and timings will be recorded beside observed process counts.
The workload illustrates required invalidation and reuse, not a speed
benchmark or unrelated baseline.

Primary references: GCC's documented dependency-output option meanings
(https://gcc.gnu.org/onlinedocs/gcc/Preprocessor-Options.html), and WG21
P1689R5 source dependency inputs/ordering
(https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2022/p1689r5.html).
Native dependence facts are genuine CXC data, not host compiler output.


A second independent source workspace uses two real primary named module
providers and one ordinary Native importer. Cold compilation is one genuine
batch process with three separate TUs and a link; unchanged is no new
compiler or link. A private provider body edit changes runtime from 42 to 43
without changing the existing typed exported public semantic projection.
Only its real provider unit rebuilds and relinks; the ordinary importer and
other provider retain prior accepted object identities. A newly added actual
public export changes that projection while the consumer source bytes stay
unchanged. The affected provider and importer really rebuild and link, and
the unaffected module remains cached. A further unchanged run reuses all
selected products. No body safety is inferred from an ordinary import.
