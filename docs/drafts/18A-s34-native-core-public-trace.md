# S34 independent actual installed Native Core public package consumption

Use the exact final installed SDK whose selected optional component closure
includes the production Core headers and public named module; no access
to source support headers, no alternate compiler or rebuilt provider.
Three actual SDK discovery requests observe core alone, core-headers,
and core-module (which requires core-headers). Selected header files are
the bounded 25-file authored closure at sysroot/usr/lib/cxc/core-headers/include;
core-only resolves no optional header or module payload. Selected header
inspection checks extent via actual path evidence with zero header payload
bytes read; actual compiler later reads selected headers. Named module
inspection validates actual BMI/object for cx.core and two export records,
separate from the existing optional cx.sdk module. Check actual physical
opens using per-PID strace -yy FD path evidence, not observer reads.

Three independently compiled actual ordinary Native Core header translation
units exercise different functionality from S30–S33: the `<cx/core.hpp>`
umbrella (numeric/Result/collections/matrix); selected narrow text/UTF-8/CSV
headers; selected narrow regex headers. Explicit
`--sdk-component=core-headers` and installed sysroot, no source `-I` or
host-standard-header fallback. Actual `--dependency-facts` enumerates
selected real canonical installed header inputs, input bytes, identities
and include probes for each unit; independently observe actual opens and
require each real declared input. The genuine ELF object contains the
defined exported caller symbol. Header units do not read or rebuild an
optional BMI or provider object.

Two separate ordinary Native named-module importer translation units
each contain 16 repeated import cx.core declarations and 32 actual
calls to the two public bool C-linkage predicates, with boundary
inputs. Expected actual producer importRequests=16, modulesLoaded=1,
moduleReuses=15, bmiRecordsRead=typedBindings=importedFunctions=2 per
translation unit, and 32 physical external call relocations. Actual
binary BMI read-back binds byte-range u32 and capacity-range i32
signatures, boolean result and noexcept. One typed BMI read per
independent compiler invocation may not be confused with one read
across separate processes; only actual intra-invocation reuse is
claimed. Object files show true selected exported and imported symbols;
no generic Strict body claim, no copied declaration pretending import.

One internal Native link combines all five consumer objects and the
selected real installed cx.core provider object, with actual SDK
runtime closure admitted by linker. Require accepted input/image/link
proof, known physical executable bytes and runtime42 only after all
three header and two module translation unit predicates succeed. The
direct ordinary typed module does not prove imported body safety:
a compile-only Strict importer must reject with no new object/facts.
Unsupported sdk target must also reject; existing accepted objects
unchanged and no rejected products executed.

Primary references: ISO C++ working draft module interface and import
semantics (https://eel.is/c++draft/module.interface,
https://eel.is/c++draft/module.import); the implementation-limited BMI
identity is an actual product file, not assumed portable (GCC's own
CMI documentation https://gcc.gnu.org/onlinedocs/gcc/C_002b_002b-Modules.html
illustrates compiler-specific artifacts but is not the used frontend).
No claim of general Core template or ABI portability.

`tests/cx_s34_native_core_public_trace_cli.py` uses the current actual
installed CXC and isolated temporary sources/results only. Count exact
CXC query, compile, internal link and target processes with actual
per-PID trace, actual header reads/typed import work/physical ELF and
monotonic timing. No IP/foreign compiler/unsupported old fallback,
no baseline or duplicate production build, no S35 functionality.

## Actual first-run acceptance (dedicated Linux x86-64)

Exact current installed native-core-module SDK and exact frozen runner
passed all 12 actual invocations first attempt, exit0; observed outer
elapsed 5.665227523 s. Raw evidence
`/evidence/S34/receipts/independent.log`, `independent.time`,
and `independent/` (real stdout/stderr, PID traces/events).
No repeat benchmark/build.

The actual SDK discovered installed core/core-headers/core-module,
with selected core-only 28 path probes and zero optional header/BMI/object
work, selected headers 58 probes, 25 real headers totaling 77,873
extent bytes and zero header payload reads, and selected module 64 probes
with same header extent/zero payload bytes and actual BMI383 bytes,
ELF object2,464 bytes, two typed records verified. Base manifest3348
bytes, real runtime archive3374 bytes/two members, driver64 bytes and
eight core header file records per discovery; unrelated cx.sdk payload
counts all zero. Actual query durations 160,350,217/186,528,833/
190,702,632 ns. Inspector file opens32/62/68 and reads9/9/13 respectively.
This is actual selected closure work, not a time comparison benchmark.

Actual ordinary installed header TU observations:

| TU | Real installed headers | Actual input identities incl source | Input bytes incl source | Include probes | Actual ELF bytes | Measured compile ns |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| collections umbrella | 23 | 24 | 77,712 | 35 | 8,768 | 1,820,432,932 |
| text/UTF-8/CSV | 7 | 8 | 25,365 | 14 | 15,904 | 452,052,551 |
| regex | 8 | 9 | 30,743 | 12 | 23,472 | 484,922,477 |

Every actual selected installed header above had two observed successful
opens; raw path/extent/open records retained in actual dependency output.
No optional BMI/provider object or source support path read during those
header compiles. Distinct public consumers exercised real numeric/Result,
vector/ring/matrix, raw ByteText/UTF-8/CSV, and matcher behavior; no
compilation of provider or legacy fallback.

Actual module relay/main separate objects 2,608/2,904 bytes. Each
reported 16 import requests, 15 same-invocation module reuses, one
physical BMI open/read383 bytes, two decoded/bound records and two
lowered imported symbols, four typed signature checks, two visible
binding checks, 32 real typed imported calls. Each physical ELF caller
contained exactly 16 direct external call relocations for each
actual predicate (64 total across both), with public bool result,
u32/i32 parameter, C linkage and noexcept from real BMI records.
Distinct process reads total766 bytes/four records, not one global
read or proof of imported bodies. Actual importer elapsed
178,707,651/197,200,678 ns.

Actual internal linker combined five distinct consumer objects, installed
provider object and runtime: seven objects, 328 relocations, accepted
input/image proof and 24,576-byte executable. Link elapsed716,792,235
ns; genuine target returned42 after all header/module predicates,
target elapsed9,569,046 ns. Actual Strict importer refused rc1 with
"native module importer cannot prove imported body safety in Strict
mode", no object or import proof. Unsupported target refused rc2
"unsupported Native SDK target: unsupported-core-test". Prior accepted
objects were preserved and no rejected target was executed.

Actual process counts four queries (one rejected), six compiles (one
rejected), one internal link, one accepted target; 1,584,121 raw trace
bytes. openat645/read401/newfstatat1613/readlink2164/mmap269/munmap15/
brk78, connect0/getdents64=0/statx=0. No foreign compiler or host-header
fallback and no IP connect; actual target made zero mmap.

