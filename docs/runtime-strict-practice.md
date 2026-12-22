# Strict host runtime packages

`cxrt` and `cxabi` are workspace packages built with their declared C++29
profile and explicit CXC Strict policy. Their manifests require categorized
`unsafe`, a `SAFETY` comment for every grant, and an upper limit on grant blocks.
They do not exempt a package or an entire function from checking.

Both libraries retain their existing binary interfaces. `cxabi.h` remains an
ISO C header; `cxabi_jobs_v1` and `cxabi_parallel_v1` keep their names, parameter
types, status values and `noexcept` C++ declarations. Neither allocation nor a
C++ exception transfers across the C ABI. A caller retains ownership of the
callback context and optional output slot until the synchronous call returns.
The context must permit concurrent callbacks, and callbacks must not race with
the runtime's writes to the optional output slot.

The runtime keeps the original atomic index allocation, earliest failing index,
thread-creation fallback, nested automatic budget and scoped `std::jthread`
collection. The worker collection is destroyed, and every started worker is
joined, before the callback closure and its borrowed atomic counters expire.
Scalar closure inputs are copied. The thread-local nesting flag is restored by
RAII during normal return and exception unwinding. `std::jthread` requests stop
on destruction; the existing callback ABI has no stop-token parameter, so
pending-work cancellation continues to use the shared failing-index atomic.

The source now initializes affinity storage and all system-query output slots
explicitly, reads them only after success, and uses explicit unsigned
conversions after positive range checks. A nonempty direct C++ dispatch with a
null callback now throws `std::invalid_argument` before launching a worker.
The C ABI already rejected that input; a zero-length null callback still works.

The Linux compiler audit records these local boundaries:

| Package | Category | Blocks | Preconditions reviewed by the maintainer |
| --- | --- | ---: | --- |
| cxrt | `ffi` | 6 | Fixed read-only cgroup paths; one close per successful open; correctly sized, initialized synchronous POSIX query output |
| cxrt | `variadic` | 2 | Literal `%llu` formats and live `unsigned long long` outputs |
| cxrt | `global` | 2 | Writes affect only this thread's nesting flag; the previous value is restored |
| cxrt | `indirect_call` | 1 | Valid callback; caller-owned context lives through all joined callbacks |
| cxabi | `pointer_deref` | 2 | Optional caller output is checked for null and remains writable until return |

Windows replaces the Linux measurement and cgroup paths with two small Win32
`ffi` grants, leaving five `cxrt` and two `cxabi` grants on that platform. The
shared manifest's `cxrt` limit of eleven is an upper bound for either platform.

Run the actual package, compiler and ABI regression from this checkout:

```sh
python -I tests/runtime_strict.py \
  --cx /absolute/path/to/cx \
  --cxc-root /absolute/path/to/complete/cxc-sdk \
  --work /absolute/path/to/temporary-parent \
  --out /absolute/path/to/runtime-strict-results.json
```

The script builds only the `cxabi` closure (`cxrt` and `cxabi`, two translation
units), using the package manifests and the selected CXC SDK. Its report keeps
actual compile/link commands and source/tool hashes, including all six C++29
profile options: `-std=c++29`, `-fmodules`, `-freflection`, `-fcontracts`,
`-fcontract-evaluation-semantic=enforce` and `-fpattern-matching`. It asks the
compiler for `safety audit` evidence and requires zero unsafe functions, the
expected block inventory and comments. It removes each reported grant from a
private source copy and requires that the corresponding real compiler
diagnostic returns. Other negatives check a wrong capability, an anonymous
grant, uninitialized use, an ungranted C call, a missing SAFETY explanation and
a zero-block budget.

The runner prepends only the selected SDK's `bin` directory to its inherited
`PATH`. This also lets the raw GNU C frontend find that SDK's DLL dependencies
on Windows; it does not select a different C compiler or change the SDK. Both
client executables link statically. Their C and C++ frontend hashes are pinned
separately and checked again when the test ends.

The original `tests/host_abi.c` is compiled as ISO C17; the original
`tests/host_runtime.cpp` is compiled as an ordinary C++29 client and linked to
the newly Strict-built archives. These clients exercise real C linkage,
exactly-once dispatch, job-budget limits, nested dispatch, cancellation,
lowest-index exception ordering and exception containment. A second Strict C++
client checks the C ABI function type, ordinary C++ calls, the new null-callback
guard and a locally granted C ABI call. This keeps library migration evidence
separate from ordinary client compatibility evidence.

The acceptance test has run on native Linux x86-64 and native Windows x86-64
GNU. It does not establish behavior on another architecture, compiler backend,
or operating system.

The audit explicitly reports `completeMemorySafetyProof: false`. The grants
carry caller and platform preconditions; a compiler acceptance does not prove
those preconditions. The standard library implementation, arbitrary foreign
callbacks, data-race freedom and all possible thread-creation schedules are
not exhaustively verified by this test. The other CX packages, including
`src/parallel.hpp`, have not been relabelled Strict by this change. This work
does not start a Formal project or assert a new Lean proof.
