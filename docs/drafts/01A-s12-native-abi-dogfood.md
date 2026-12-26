# S12 default Native Strict scalar ABI and external symbol dogfood (draft)

The independent two-source package enters through the normal local CX
build/run interface with no alternative compiler, host fallback, standard
library or third-party SDK. Each TU defines an eight-int function which
checks all first six inputs, then returns either the eighth parameter or
the seventh according to its actual runtime branch. Two calls supply
different seventh/eighth values, and the caller checks both actual results
before returning its observed first value (42 in main). This exercises six
integer-register parameters and two stack arguments under the admitted
Linux x86-64 scalar ABI, not merely an incidental constant return. Each
TU also exercises an actual unsigned/bool parameter function and unsigned
return. The separate auxiliary TU is another compiled witness, not a
claimed cross-TU Strict call.

Every actual compiler invocation's C++26 option must match the sole
current `native-abi-scope-v1` accepted per-TU safety policy, mode 1 and
zero unsafe/errors. Prior required type/lifetime, CFG/LowIR, machine and
object proof facts remain required. validatedABI=true; actual ABI function,
call, parameter, return, register, stack, stack-byte, symbol/mangled/
C-linkage metrics obey the admitted scalar profile's producer invariants.
The ABI counts include both checked incoming and outgoing parameters;
stack bytes are eight per stack argument, ABI call count is actual
selected calls, symbol checks cover emitted machine functions, and ABI
function count includes actually pruned functions. No invented equality
with a full ABI or future cross-TU safety closure is asserted. Each witness
requires its meaningful actual call/stack/register counts to be positive
and at least the needed incoming/outgoing argument work.

The actual generated objects are read without modification. ELF64 ET_REL
EM_X86_64, serialized byte size, actual executable function extents and two
emitted direct-call relocations to the exact eight-int Itanium C++ symbol
are observed independently. The real two distinct objects are passed to
CXC's internal Native linker and the application actually runs with 42,
without an external compiler or linker. Accepted object copies and traces
are retained as evidence.

Three same-path Strict negatives require exact actual source diagnostics:
a call with an external declared target whose body is defined in the other
TU but remains unproved to current Strict; a variadic signature/call beyond
the admitted scalar ABI; and a pointer signature/call outside the present
profile. Each must have no rejected object or accepted sidecar, no link,
and no stale program invocation. Restoring the original source actually
rebuilds, internally links and returns 42 after each negative.

A separate **explicit ordinary Native ABI** fixture has an independent
provider TU defining `abi_bridge(int,int,int,int,int,int,int,int)` and a
consumer TU declaring and calling it twice with the same meaningful
parameter/result checks. The ordinary test invokes only the same actual
CXC Native frontend and internal linker directly, not a retry of any
rejected Strict input and not a CX default-mode fallback. It proves the
actual global undefined consumer symbol matches the real globally defined
provider function `_Z10abi_bridgeiiiiiiii`, and that two actual consumer
direct-call relocations target that exact symbol, using a read-only
bounded ELF observer. It internally links the two independent objects and
executes to 42. No Strict report is requested or accepted for this
ordinary Native interoperability evidence; native/external reference
compiler interoperability is separately exercised by producer-level ABI
tests where supported.

Actual default Strict and explicit ordinary Native compile/internal-link/
app invocation counts and monotonic elapsed seconds are separately
recorded from the same traced processes, along with actual producer ABI
work and observed symbol/relocation bytes. Whole workflow time is also
recorded; none is an isolated benchmark or claimed optimization gain.
Pure units verify report and inert malformed-header guards, not actual
execution, and never generate, link or execute a corrupted object.

Reproduce:
    python3 tests/s12_native_abi_unit.py
    python3 tests/s12_native_abi_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual whole-stage run pending. Existing S01–S11 proof consumers refer to
the sole updated scope and mandatory ABI facts; earlier source semantics
are unchanged. Current Strict is partial (`fullStrict=false`); no new
linker/runtime, foreign fallback or general cross-TU safety claim is made.

Primary references:
- x86-64 psABI: https://gitlab.com/x86-psABIs/x86-64-ABI
- Itanium C++ ABI functions and external names: https://itanium-cxx-abi.github.io/cxx-abi/abi.html
- ELF sections and symbols: https://gabi.xinuos.com/v42/elf/03-sheader.html
