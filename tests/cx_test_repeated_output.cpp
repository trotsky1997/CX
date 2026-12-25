// SPDX-License-Identifier: Apache-2.0
#include <cx/test/unit.hpp>
#include <cassert>
#include <iostream>
#include <string>

using namespace cx::test;

int main() {
    Registry registry;
    int calls = 0;
    assert(registry.add_function("output", "mixed", [&](Context& ctx) {
        ++calls;
        if (calls == 1) {
            std::cout.write("a\0bx", 4);
            std::cerr << "failure";
            ctx.require(false, "fatal");
        }
        if (calls == 2) {
            std::cout << "ok";
            std::clog << "s";
            ctx.skip("fixture unavailable");
        }
        std::cout << "last";
        std::cerr << "xyz";
    }));
    RunOptions options;
    options.repeat = 2;
    options.capture_output = true;
    options.max_stdout_bytes = 3;
    options.max_stderr_bytes = 2;
    const auto original_out = std::cout.rdbuf(), original_err = std::cerr.rdbuf();
    auto results = run(registry, options);
    assert(results.tests.size() == 2 && results.failed == 1 && results.skipped == 1);
    const auto& first = results.tests[0];
    const auto& second = results.tests[1];
    assert(first.status == Status::failed && first.repetition == 0 && first.output);
    assert(second.status == Status::skipped && second.repetition == 1 && second.output);
    assert(first.output->stdout_bytes == std::string("a\0b", 3) && first.output->stdout_truncated);
    assert(first.output->stderr_bytes == "fa" && first.output->stderr_truncated);
    assert(second.output->stdout_bytes == "ok" && !second.output->stdout_truncated);
    assert(second.output->stderr_bytes == "s" && !second.output->stderr_truncated);

    options.repeat = 1;
    options.max_stdout_bytes = 4;
    options.max_stderr_bytes = 3;
    auto next = run(registry, options);
    assert(next.ok() && next.tests.size() == 1 && next.tests[0].output);
    assert(next.tests[0].output->stdout_bytes == "last" && !next.tests[0].output->stdout_truncated);
    assert(next.tests[0].output->stderr_bytes == "xyz" && !next.tests[0].output->stderr_truncated);
    assert(first.output->stdout_bytes == std::string("a\0b", 3) && first.output->stdout_truncated);
    assert(second.output->stderr_bytes == "s" && !second.output->stderr_truncated);
    assert(std::cout.rdbuf() == original_out && std::cerr.rdbuf() == original_err);

    // Fail-fast releases the streams after the first failed invocation
    // and creates no capture result for invocations that never started.
    Registry fail_fast;
    unsigned entered = 0;
    assert(fail_fast.add_function("capture", "fail", [&](Context& ctx) {
        ++entered;
        std::cout << "stop";
        std::clog << "reason";
        ctx.check(false, "failure");
    }));
    assert(fail_fast.add_function("capture", "later", [&](Context&) {
        ++entered;
        std::cout << "must not run";
    }));
    RunOptions bounded;
    bounded.capture_output = true;
    bounded.fail_fast = true;
    bounded.repeat = 2;
    const auto stopped = run(fail_fast,bounded);
    assert(entered == 1 && stopped.selected == 2 && stopped.repeat == 2);
    assert(stopped.tests.size() == 1 && stopped.failed == 1 && stopped.tests[0].output);
    assert(stopped.tests[0].output->stdout_bytes == "stop");
    assert(stopped.tests[0].output->stderr_bytes == "reason");

    Registry uncaptured;
    assert(uncaptured.add_function("capture", "plain", [](Context&) {}));
    const auto plain = run(uncaptured);
    assert(plain.ok() && plain.tests.size() == 1 && !plain.tests[0].output);
    assert(stopped.tests[0].output->stdout_bytes == "stop");
    assert(std::cout.rdbuf() == original_out && std::cerr.rdbuf() == original_err);
}
