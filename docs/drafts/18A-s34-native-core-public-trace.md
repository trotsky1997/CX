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

