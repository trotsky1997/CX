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

## Actual first final WSL gate

All 15 exact independent invocations passed under per-PID real process/file
tracing, total monotonic 32,253,935,023 ns including observation. The
actual public invocation outcomes (compiled units / links / executed exit,
elapsed ns) were:

| Case | Compiled | Link | Result | Actual elapsed ns |
|---|---:|---:|---:|---:|
| Source cold | 8 | 1 | 42 | 1,690,671,331 |
| No change | 0 | 0 | 42 | 942,922,506 |
| Unrelated header | 0 | 0 | 42 | 933,428,146 |
| Same-stat source | 1 | 1 | 43 | 1,299,998,988 |
| Same-stat shared header | 4 | 1 | 47 | 1,661,331,630 |
| Newly present header | 1 | 1 | 48 | 1,350,674,292 |
| Failed source | one attempted, rejected | 0 | no run | 650,462,902 |
| Recovered source | 1 | 1 | 49 | 1,221,711,076 |
| Default Strict refusal | 0 | 0 | no run | 438,563,069 |
| Final unchanged | 0 | 0 | 49 | 911,305,802 |
| Module cold (one actual batch) | 3 | 1 | 42 | 1,080,881,679 |
| Module unchanged | 0 | 0 | 42 | 604,593,357 |
| Module private body | 1 | 1 | 43 | 889,935,333 |
| Module public interface | 2 | 1 | 43 | 1,055,516,984 |
| Module final unchanged | 0 | 0 | 43 | 577,612,387 |

Real source objects totaled 7,224 bytes throughout; accepted executable
4,096 bytes. The cold eight actual dependency reports observed 1,090 input
bytes, 12 input identities and six probe attempts. The single source
change measured 48 bytes/one identity/zero probes, shared-header change
460 bytes/eight identities/four probes, new include probe 204 bytes/two
identities/two probes, repaired source 48 bytes/one identity/zero probes.
Unchanged and unrelated cases emitted zero new compiler dependency work.
The newly present include actually changed the earlier absent-candidate
record and caused one, not all, TUs to compile.

The cold local cache validation recorded nine real records including link,
eight proofs/9,088 bytes, 38 input-read attempts/10,018 bytes, 17 output-read
attempts/20,408 bytes and one receipt write. No-change and unrelated-header
each hit all nine requests with those same validation costs, zero record or
receipt writes, one unchanged receipt and zero actual compiler/link
processes. The same-stat single source change hit seven requests, stored
two records; shared header hit four and stored five. New include and repaired
source each hit seven and stored two records; final unchanged hit all nine,
with eight proofs/9,200 bytes, 41 input-read attempts/10,093 bytes and
17 output reads/20,520 bytes, again zero writes.

Actual failed source was app/unit02.cpp:1:44, undeclared name
(compiler-text, one CXC compile attempt failed, no link/target).
Default Strict refusal was "native CXC currently supports selected local
source-only project targets", no compile/link/target (two capability
queries only). Prior intact accepted object/executable bytes were observed;
the repaired source really produced changed executable semantics.

The module cold single actual CXC batch emitted three distinct object units
6,720 bytes and two BMIs totaling 442 bytes, one real link, same 4,096-byte
executable. Cold/unchanged module validation each observed three proofs
18,549 bytes, 11 input-read attempts/7,891 bytes and 14 output-read
attempts/37,860 bytes; unchanged four hits/requests, zero receipt writes.
The private-only same-stat body change really compiled one provider,
retained the unaffected provider and ordinary importer objects (two reuse),
kept the actual accepted public typed signature projection equal, linked
and returned 43. Its validation observed 13,293 proof bytes, 12 input
reads/8,040 bytes and 14 output reads/32,604 bytes, two hits/two new
records. Adding a public export with unchanged importer source compiled
provider and ordinary importer (two separate CXC compiler processes), reused
only the unaffected provider, linked, returned 43; actual object set grew
to 7,040 bytes and BMI set 622 bytes. Validation observed three proofs
8,026 bytes, 12 input reads/8,276 bytes and 14 output reads/28,137 bytes.
The final module no-change hit all four requests/zero writes and no real
compiler/link process, reusing the accepted paths. No imported Strict
body-safety assertion was created.

Aggregate audit counted 15 CX, 58 CXC (30 capability queries, 19 individual
compile attempts, one batch and eight internal links) and 13 valid target
executions, no foreign tools/IP connections. Actual traces 162,940,896 bytes,
openat 4,416, read 12,970, newfstatat 12,223, readlink 39,309,
getdents64 128, connect 0, statx 0. The workload measures real work avoided,
not a controlled baseline or general speedup. Warm elapsed still includes
bounded necessary content validation and capability/process overhead.

