# cx-test registry, context and runner

`cx/test/unit.hpp` provides the self-contained unit-test core in `cx::test`.
It uses the standard library, without another test framework, JSON, a subprocess
or the legacy scenario adapter. The implementation is in
`support/cx/test/unit.cpp`; registration does not execute a test body or fixture.

```cpp
#include "cx/test/unit.hpp"

CX_TEST("arithmetic", "answer") {
    int value = 6 * 7;
    CX_REQUIRE(value == 42);
    CX_CHECK(value > 0);
}

int main() { return cx::test::run().exit_code(); }
```

Each declaration has explicit suite, name, tags and registration source. Its
stable ID is the UTF-8 byte-escaped `suite/name`: delimiter, percent and other
non-identifier bytes are escaped. It is not derived from registration order,
source line or a hash. `Registry::list()` and the runner sort by suite/name.
Invalid names, missing factories and duplicate IDs are recorded as structured
`RegistrationIssue`s. A run with registration issues executes no tests and
returns exit code 2. Duplicate source records are ordered independently of
translation-unit registration order.

`CX_CHECK` evaluates its expression exactly once and records a sourced pass or
failure. A false or throwing predicate continues the current phase.
`CX_REQUIRE` records the same information but aborts the phase on failure.
`CX_SKIP(reason)` records the request and interrupts the phase. Context methods
and free `cx::test::check`, `require` and `skip` are also available for clients
that do not use macros. Assertions outside an active context produce a logic
error. Nested runs restore the outer context and keep their event sequences
separate.

The opt-in `cx/test/short_macros.hpp` supplies `CHECK`, `REQUIRE` and `SKIP`.
It reports a compile-time macro-name conflict rather than overwriting an
existing framework's names. `unit.hpp` only declares prefixed macros. Header
macros are separate from the callable API available to module consumers.

`SourceLocation::current()` records the actual caller information provided by
`std::source_location`. Empty file/function strings and zero line/column mean
unknown. An unhandled C++ exception has its actual lifecycle phase and message,
with unknown coordinates; the registration location is kept separately in
`TestResult.info.source`. Diagnostic text is not parsed into fabricated points.

Fixtures derive from `Fixture` and implement `body(Context&)`; optional hooks
are `set_up(Context&)` and `tear_down(Context&)`. `CX_TEST_F` generates a body for
a derived fixture. Programmatic registration uses a `FixtureFactory`, so every
test repetition constructs a fresh fixture. The phase rules are:

- A construction failure or null factory result fails the case without calling
  hooks on an unconstructed object.
- A normally returning setup runs the body, including after nonfatal checks.
  A fatal assertion, exception or skip in setup suppresses the body.
- Every successfully constructed fixture attempts teardown after setup/body,
  including after interruption. Body and teardown failures both remain in the
  event sequence.
- A failure takes precedence over skip. Skipping cannot erase an earlier
  assertion failure, and a teardown failure can fail a skipped body.

The C++ object is released after teardown. This core runs hooks serially on the
calling thread; it does not provide worker-thread assertion aggregation or
intercept process termination/signals. User process state and user I/O are not
reset by constructing a fresh fixture.

An independent registry and explicit selection can be used without static
registration:

```cpp
cx::test::Registry cases;
cases.add_function("local", "answer", [](cx::test::Context& context) {
    context.check(6 * 7 == 42, "answer");
}, cx::test::SourceLocation::current(), {"fast"});

cx::test::RunOptions options;
options.filter = [](const cx::test::TestInfo& info) {
    return info.id == cx::test::stable_id("local", "answer");
};
options.repeat = 3;
const auto results = cx::test::Runner{}.run(cases, options);
```

The runner snapshots registration before selecting or executing. Each repetition
is a complete round in stable case order and has a zero-based `repetition`
number, while its test ID remains unchanged. Zero repetition is an explicit
configuration error. A filter selecting nothing returns an empty result.
`fail_fast` stops after a failed case completes its teardown and result.
Selection/harness errors are configuration failures, rather than synthetic
passing cases.

`RunResult.tests` contains actual results and ordered assertion/exception/skip
events. `selected` counts selected identities, while `passed`, `failed` and
`skipped` count completed repetitions. Lifecycle flags distinguish started and
completed setup/body/teardown. Exit code is 2 for registration/harness errors,
1 for failed cases and 0 otherwise. `TestResult.elapsed_ns` measures the actual
steady-clock interval covering fixture construction, hooks, body and destruction.
`RunResult.elapsed_ns` covers the entire serial run, including selection and result
collection. Both fields are unsigned nanoseconds; a zero interval is valid at the
clock's resolution. They are collected only when a client actually calls the
runner. Report formats and CLI selection can consume these returned values.

The existing `cx/test.hpp` retains `cx::scenario`, `memory_scenario` and
`resource_scenario` and their legacy result framing. New unit APIs neither
replace that header nor require its JSON dependency. Dedicated source cases in
`tests/cx_test_legacy_compat.cpp` exercise both headers in one process.

Unit sources cover actual registry, assertion, phase, fixture, filtering and
nested-run behavior in `tests/cx_test_unit.cpp`, with short-name cases in
`tests/cx_test_short_macros.cpp`. These files and the example were written
without compiling or running the framework, tests or programs.

## 可选日志和进程适配

`CX::TestLogging` / `import cx.test.logging;` 将调用者提供的 `cx::logging::Logger` 与 `log_run_result` 结合，写入稳定用例 ID、耗时、状态和失败事件。

`CX::TestProcess` / `import cx.test.process;` 可用显式 ProcessCommand 和 CaptureOptions 捕获本地被测试程序，检查退出状态及有界 stdout/stderr。

RunnerOptions 使用 `seed` 重现同一运行模式的用例顺序，`max_invocations` 限制选中用例与 repeat 的总调用数，并可传入 `std::stop_token` 协作停止。Runner 会完成当前 fixture 清理后停止领取后续任务，测试体可通过 Context::stop_requested() 响应停止。独立 CLI 提供 --seed N 和 --max-invocations N。

可选 CX::TestFS / cx.test.fs 的 TemporaryFixture 在每次 setup 创建调用者指定 parent 下的独立目录、提供拥有型临时文件并在 teardown 期间报告资源失败；仅管理 fixture 创建的资源和空目录。

独立 runner 的 JSON 模式默认逐用例捕获 C++ cout/cerr/clog，RunOptions 可设置独立的 stdout/stderr 字节上限。报告包含实际捕获文本、精确 byte 数组及截断状态，JUnit 含 system-out/system-err；串行 Runner 负责恢复全局流，受控子进程适配负责 OS 级 stdout/stderr。

原生工作区用例 cx-test-cpp2-example 的 Cpp2 main 调用实际 Registry、Runner 与 JSON report，C++ native test 项目见 cx-test-example。
