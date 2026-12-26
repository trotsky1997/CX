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
compiler-provided assumption. The direct reader rejects an importer before
its providers without publishing artifacts; that invalid request is never run.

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

