# 01A S25 Native module batch independent trace

Scope: one Linux x64 target and C++26 edition, distinct local primary named
interface providers, and ordinary Native importer(s). A batch is not a merged
translation unit and this scope does not assert imported-body Strict safety.
Each provider compiles with its actual prior Strict policy and emits its own
ELF object and BMI; the explicit Ordinary application imports actual named
modules and links with the internal cxclinker. Provider-to-provider imports,
partitions, arbitrary SDK formats and incremental invalidation remain outside
this stage.

The executable independent trace is tests/cx_s25_native_module_batch_trace_cli.py.
It authors an isolated local workspace with eight selected providers, each 32
real exported C-linkage scalar functions and one private helper. The unused
member contains a deliberately invalid definition and must never be compiled.
The ordinary importer has eight repeated passes through all module imports
and actually calls all 256 exports; the linked result must be 42. The
physical observations compare each bounded binary BMI's real records with its
provider facts and actual ELF defined symbols; the importer has real undefined
global symbols and PC-relative direct-call relocation fields. The independent
reader only observes valid produced artifacts. The batch is one actual CXC
process and the final link is a separate actual CXC internal-link process.
The report counts provider write/readback, shared decoded reuse, physical
bytes and typed bindings, not invented parallelism or shared object identity.

The CX public interface has one app source in this scope. A distinct public
CXC batch uses two providers, two actual importer TUs and four retained BMI
lookups, exercising real cross-consumer reuse (not two separate processes
each loading on its own). Both importer TUs call the selected exports, and the
linked program's runtime checks both caller results before returning 42.
Each importer reports zero physical BMI reads; its logical bound records and
unique module lookups are counted independently from repeated imports.
The actual link and executions are part of the instrumentation, not a
compiler-provided assumption. The direct batch orders provider compilation before consumers even if a
consumer leads the input request, and rejects an unknown provider mapping
without publishing artifacts; that invalid request is never run.

Controlled CX negatives are default Strict admission, private helper lookup,
unknown import, mismatched primary name and dependency cycle. None may link
or execute, and the prior valid artifact generation remains byte-for-byte
unchanged; a new valid generation after source restoration must run 42.
Record monotonic wall intervals for actual invocations, physical objects/BMIs,
summary counters, and per-PID real exec/file events under strace -ff -ttt.
No foreign executable or IP connect is admitted. This is not a timing
benchmark or a claim of incremental cache persistence across invocations.
No artifact digests are checked by this test.

Primary references: working draft [module.unit]
(https://eel.is/c++draft/module.unit), [module.import]
(https://eel.is/c++draft/module.import), and WG21 P1689R5
(https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2022/p1689r5.html).
The draft specifies exported visibility and interface dependency ordering;
P1689 describes source dependency information and build ordering. The
scope's explicit task-owned TSV and typed BMI are CXC-native interfaces,
not a claim of complete standardized module or P1689 interoperability.


## Actual final WSL receipts

The exact final native toolchain and CX artifact passed all 11 independent
invocations (overall monotonic 14,315,071,767 ns under actual process/file
tracing). The first observer had correctly reached a provider identity
rejection but expected the substituted module name rather than the actual
source diagnostic. The final tested observer requires the genuine
provider00/interface.cppm:1:1 error, "native module provider name or primary
interface does not match". The product was unchanged; the first raw receipt
is retained.

The selected group was eight providers and one importer: nine units compiled
in one CXC process, with manifest 8,215 bytes and 45 actual path checks.
Eight physical BMI writes and eight validated readbacks contained 256 records
and 53,152 bytes each direction. Eight retained unique consumer-module
lookups and 56 same-source import reuses accounted for 64 actual import
requests; 256 signatures were bound and 256 selected calls occurred.
The 106,944-byte provider object set and 23,480-byte importer object had
130,424 bytes total. Observed actual importer direct-call relocations were
256 distinct E8 sites, and the internal link reported ten objects/274
relocations (including the real runtime object); the 12,288-byte executable
returned 42. Actual batch producer elapsed was 1,070,137,309 ns; per-PID
traced batch process 1,125.419 ms, link 219.123 ms, target 0.729 ms; full
public invocation 1,878,035,474 ns including discovery, file observation,
publication and target. The restored source produced a new separate
generation with the same measured work and byte extents, again 42:
batch elapsed 1,093,104,343 ns and full invocation 1,887,198,881 ns.
This is actual single-run evidence, not a controlled speed comparison or
incremental cache claim.

The independent direct group began with a consumer row and was executed
provider-first by the real batch. Four actual units (two providers and two
consumers), manifest 2,393 bytes and 18 path checks, produced 39,976 object
bytes, two writes/two readbacks with 64 BMI records and 13,288 bytes each
direction, four retained consumer-module lookups, eight source import
requests, four repeated source imports, and 128 actual typed bindings and
128 direct calls. Both consumers reported zero physical BMI reads; the
physical records were decoded once per provider and reused across TUs.
Batch elapsed 317,670,428 ns; actual traced batch process 356.766 ms,
separate internal link 84.604 ms and executable 0.692 ms returning 42.
Unknown mapped module trace_absent refused with exact diagnostic
"unknown native module batch provider trace_absent" and no products.

All five public CX negative cases returned 1: default Strict admission
explicit Ordinary required, private helper actual app/main.cpp:67:14
undeclared function name, actual app/main.cpp:1:1 missing trace_unknown
mapping, provider primary name mismatch above, and real package cycle
provider00 -> provider01 -> provider00. The default/cycle cases did not
start any CXC process; the three other failures started one actual batch
compiler each, but no link or execution, and all prior objects, BMIs,
proofs, request and executable bytes/generation set remained unchanged.
The direct invalid mapping also refused before emitting any artifact.

Aggregate actual audited events: seven CX and 20 CXC processes (ten
capability queries, seven batch attempts, three internal links) plus three
valid target executions. Traced 58,902,609 bytes, actual openat 1,269,
read 4,042, newfstatat 17,479, readlink 19,336, getdents64 150,
statx 0, connect 0; no external compiler, linker, foreign tools or IP
connect. Physical producer work counters are distinct from actual trace
syscalls and elapsed time; these figures do not establish a benchmark
speedup or general platform compatibility.

