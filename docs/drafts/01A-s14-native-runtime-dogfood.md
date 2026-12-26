# S14 default Native Strict runtime proof and ordinary Native runtime semantics (draft)

The independent two-source package enters through normal CX build/run with
its current default Native Strict policy. Each real TU defines a closed
scalar explicitly noexcept function and a different potentially throwing
function. It evaluates true and false typed noexcept queries, then actually
calls the first function with the observed boolean results and checks both
returned values. No potentially throwing function is evaluated by the
unevaluated noexcept query. Main returns the actual first result 42; the
auxiliary TU is independently compiled and linked, not a claim of cross-TU
Strict proof.

Each emitted per-TU accepted policy must be the sole
native-runtime-scope-v1, mode 1, actual C++26 native frontend, previous
typed/ABI/LowIR/machine/object facts, actual typed runtimeFunctionChecks,
runtimeCallChecks, noexceptFunctionChecks and noexceptExpressionChecks,
and zero errors/unsafe. The selected positive needs real explicit
noexcept function/call and two query checks. The actual link uses the two
independently emitted objects and real CXC internal validated link/image
proof; read-only actual ELF image bytes/entry and program segment bounds
match the accepted receipt. No external compiler or linker executes.

Three same-path compile-only negatives exercise current scoped refusal of
an explicit noexcept function with a throw, a local thread_local variable,
and a polymorphic/RTTI source shape beyond the current Strict class and
runtime proof. Exact actual source diagnostics are required. Each failed
update has no rejected object/accepted sidecar, no link and no stale app
invocation. Restoring the valid source actually rebuilds, links and
returns 42 after each. These are narrow proof boundaries, not fabricated
successful general EH/TLS/RTTI Strict coverage.

## Separate explicit ordinary Native runtime programs

The three ordinary source programs invoke the same actual CXC Native
frontend and internal linker directly with source input, selecting the
Course runtime model rather than attempting to relink host-EH object
outputs. This is separate from, not a fallback or retry of, the default
Strict source workflow. No external standard library/host compiler/host
linker is used.

- EH: inner two automatic Guards and an outer Guard mutate a global trace
  during stack unwinding. A typed int throw is caught (rather than the
  wrong-type handler), actual reverse destruction across frames must be
  2,1,3, and the caught value must be 42. Return is 42 only if actual
  observed cleanup and caught value both match.
- TLS: an initialized thread-local int starts at 7, a zero-initialized
  one starts at 0; separate actual functions update them to 42 and 19
  and check both distinct values. Read-only actual linked ELF PT_TLS
  initialization/zero-fill template is required and its real extents and
  alignment observed. This demonstrates initial-thread Linux x86-64 TLS
  only, not arbitrary thread creation or multi-thread proof.
- RTTI: actual polymorphic Derived and sibling Other objects; an actual
  dynamic_cast through Base* must return the correct derived pointer for
  the first, null for the sibling, and actual stored and virtual call
  results both 42. No fabricated type_info or external runtime.

Each program's actual accepted link/runtime proof and ELF image are
observed, then the actual valid image runs and must return 42. Actual
runtime side effects distinguish correct behavior from mere compilation.
The link proof retains native-link-scope-v1 and requires the exact
runtimeScope=native-runtime-scope-v1, actual runtime member requests,
hits, built members, core/support objects, EH/RTTI member counts, actual
TLS file/memory/block bytes, TLS relocation count, and startup flag.
Built members equal requests less hits; core/support objects cannot
exceed linked objects; initialized file bytes do not exceed memory bytes.
Non-TLS images have no TLS work/startup. For the actual EH and RTTI
programs the corresponding real member count must be positive. For the
TLS program the real startup flag and relocation count are required,
and the actual proof file/memory bytes must equal the observed PT_TLS
template while the actual startup block covers that memory.
The emitted helper/link/runtime work facts are preserved separately from
execution evidence; static link-time counts are not mislabeled as dynamic
allocation or exception counts.

Actual default Strict Native compile/internal-link/app counts and separate
ordinary combined Native source-compile/link invocations and actual app
counts come from the real traced processes. Monotonic elapsed time includes
valid builds, actual refusals, restoration and receipt processing; not an
isolated benchmark or claimed speedup. Pure unit fixtures exercise
report/reader/diagnostic gates, not actual compiler proof, and never
generate or execute a corrupted program.

Reproduce:
    python3 tests/s14_native_runtime_unit.py
    python3 tests/s14_native_runtime_cli.py --cx ACTUAL_STAGE_CX --cxc ACTUAL_STAGE_NATIVE_CXC --work ACTUAL_WORK --receipts ACTUAL_RECEIPTS

Actual whole-stage run pending. Earlier S01–S13 source behavior remains;
current compile consumers require the sole current runtime scope and the
new actual proof counters. No S15 SDK, general external ABI/runtime,
multi-thread OS, or full Strict claim (fullStrict=false).

Primary specifications:
- C++ stack unwinding/destruction: https://eel.is/c%2B%2Bdraft/except.ctor
- Itanium EH ABI: https://itanium-cxx-abi.github.io/cxx-abi/abi-eh.html
- TLS segments: https://gabi.xinuos.com/v42/elf/07-pheader.html
- Thread storage: https://eel.is/c%2B%2Bdraft/basic.stc
- RTTI/virtual object ABI: https://itanium-cxx-abi.github.io/cxx-abi/abi.html
