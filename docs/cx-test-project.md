# cx-test in the normal project test command

An explicit native test target can use the self-owned registry, assertions,
fixtures and JSON runner through the ordinary `cx test` path. The first project
adapter uses the existing GNU/CXC native build backend: CX builds the real test
executable, invokes it in the native target's configured working directory and
consumes the JSON result from that child process. The compiler's normal language,
SDK and safety requirements continue to apply.

```toml
[dependencies]
cx-test = "workspace"

[native]
kind = "test"
label = "unit"
sources = ["tests/units.cpp"]

[native.test-runner]
kind = "cx-test"
name = "passes"       # optional literal substring of the registered test name
tag = "fast"          # optional exact registered tag
repeat = 2            # 1..1000; defaults to 1
seed = 0              # optional deterministic runner ordering; zero is explicit
max-invocations = 100  # optional positive total selected repetitions budget
fail-fast = false
```

This manifest belongs to a workspace with the real `cx-test` component. Native
source/include paths use the existing workspace-native path convention. A
standalone project can instead link an explicitly installed copy through the
existing declared dependency/material paths; declaring `test-runner` alone does
not supply or install a library. The `cx-test-example` member and
`examples/cx-test-native/units.cpp` provide a concrete workspace consumer.

The program's entry point calls the public component:

```cpp
#include "cx/test/runner_main.hpp"
#include <iostream>

CX_TEST("arithmetic", "passes") { CX_REQUIRE(6 * 7 == 42); }

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv,
                              std::cout, std::cerr);
}
```

`kind = "cx-test"` is explicit. Legacy native executables and `cx/test.hpp`
scenario framing retain their existing path. A cx-test target requires
`native.kind = "test"`; its `native.arguments` must be absent or empty because
the adapter owns its runner arguments. The same `test-runner` object is accepted
on a `native.tests` invocation override. Names/tags/IDs are literals here, even
when they contain regular-expression punctuation.

CX always passes `--format json` and a bounded `--repeat N`. Optional `seed` and
`max-invocations` configuration is forwarded as the runner's actual `--seed` and
`--max-invocations` arguments. Omitted fields retain runner defaults; the separate
legacy fuzz seed in CX options is not applied to registered tests. The invocation
budget is evaluated by the actual runner before bodies execute, and a budget
error remains an error in the nested report. `cx test --filter`
supplies the registered-name substring, `--tag` an exact registered tag and
`--repeat` a repetition override. A full case ID has the form
`package-alias/native-label/suite/test-name`, using the registry's UTF-8 byte
escaping for the last two segments; `--case` forwards that suffix as exact
`--id`. Supplying any CLI name/tag/exact unit selector replaces the manifest's
name/tag/id group. CLI selectors supplied together form an intersection. A bare
native target ID selects its configured defaults. The optional manifest `id`
also accepts the exact registered stable ID.

The standalone runner supports `--list`, `--name`, `--tag`, `--id`, `--repeat`,
`--fail-fast` and `--format human|json|junit`. Its `--list` consults the actual
registry without running a test body; JSON listing returns stable IDs with
`format = "cx-test-registry/1"`. Listing in JUnit is an explicit unsupported
operation. Invalid arguments, invalid registration and no matching tests return
2; an assertion/fixture failure returns 1; successful or entirely skipped runs
return 0.

The ordinary project command records one outer `cases` entry per stable unit ID.
Its `repetitions` array retains every actual inner result, including zero-based
repetition, lifecycle flags, assertions, source coordinates, skip/exception
reasons and elapsed time. Failure in any completed repetition fails that logical
case; otherwise a passed repetition makes it passed, and an entirely skipped
case remains skipped. Outer passed/failed/skipped counters count logical cases.
The exact inner report retains its counters of completed repetitions and selected
identities. Fail-fast leaves unexecuted selected bodies absent from results.

`unitRunners[target-id]` keeps the actual program, argument vector, working
directory, child `exitCode`, nested report and any protocol `problem`. Harness,
registration, malformed JSON, incomplete successful results and exit/report
disagreement fail the target. A problem retains bounded stdout/stderr for
explanation. Unknown event coordinates remain unknown. The adapter does not
derive source locations from messages or replace a real child exit with a
manufactured success.

The JSON runner emits one result object on stdout. By default serial cases capture C++ cout, cerr and clog up to the byte limits and include captured bytes and truncation fields in their reports. C stdio and child output can be collected through the optional process capture adapter; direct OS writes to runner stdout can interfere with the JSON protocol. Existing native target timeout and execution controls still apply.

`cx test --list` deliberately uses the existing no-build/no-run discovery path.
For these targets it reports a `kind = "runner-target"` row and planned arguments,
with an explicit statement that the executable was not run. It does not fabricate
per-unit registration facts. Per-unit `--module` selection is unsupported because
the registry report has no per-test import graph. `--affected` conservatively
reruns registered units rather than treating them as bounded scenario inputs.
The compiled module-package discovery path and legacy measurement budgets remain
separate from this native adapter.

The MSVC project backend now accepts `cx test -p <selected-package>` for an
explicit `native.kind = "test"` target using this runner. Its normal project and
workspace graph preserve the original test configuration alongside the actual
executable target. CX first completes its existing MSVC build actions, then uses
the resulting target output for each configured runner invocation. A compiler or
linker failure starts no test process. `native.tests` invocation overrides can
select different registries in that same actual executable. `--filter`, `--tag`,
`--case` and `--repeat` use the same argument helper as GNU/CXC; seed and invocation
budget use the same manifest fields and actual runner.

MSVC test stdout and stderr use separate pipes. Stderr is drained concurrently
and retained up to 64 KiB, so incidental messages do not contaminate the JSON
result. Stdout is drained with a 16 MiB retention limit; truncation is an explicit
failed result. `cx-msvc-test/1` retains the actual build report, logical `cases`,
`unitRunners`, counts and status. `unitRunners.nativeExitCode` preserves the raw
Windows process status in addition to the existing normalized process code.
`cx test --list` retains the configured-target-only behavior without executing
compiler actions or test bodies.

The initial MSVC test adapter selects one target with `-p`; workspace-wide testing,
per-unit module/source-file pattern selection, sandbox, timeout, watch,
cross-execution wrappers and legacy scenario measurement evidence have explicit
unsupported errors. This does not claim that the C++29 `cx-test-example` workspace
member or all its dependencies already have an MSVC build. A real selected MSVC
test project must meet that backend's existing language and safety rules and
supply actual compatible cx-test headers/libraries or declared component sources.

Unit source `tests/cx_test_project.cpp` covers the real manifest normalization,
argv construction, result aggregation, exit/error boundaries and normal forward
path. `tests/cx_test_msvc.cpp` connects the real MSVC project/action model to actual
Registry/Runner JSON consumption, including seed, budget, skip, failure,
truncation, build-failure and explicit invocation behavior.
`tests/cx_test_msvc_cli.py` provides optional Windows command cases for an explicit
local CX and a prepared real MSVC project containing the fixture's source and
actual compatible component materials. It exercises real build/run, separate
stderr, failure, skip and configured-target listing without simulated tools.
`tests/cx_test_runner_main.cpp` exercises actual Registry/Runner command
selection and reporting. `tests/cx_test_project_cli.py` is an opt-in command test
source taking explicit `--cx`, `--workspace` and optional `--cxc`; it uses the real
workspace target without a simulated compiler. These sources and examples were
written without compiling or running tests or programs.

Normal project CLI accepts cx test --seed N --max-invocations N for explicitly configured native cx-test targets. These settings override [native.test-runner] defaults and are forwarded through the existing watch/test command path.
