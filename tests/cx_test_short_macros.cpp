// SPDX-License-Identifier: Apache-2.0
#include "cx/test/short_macros.hpp"
#include <iostream>

CX_TEST("short-names", "explicit opt in") {
    int once = 0;
    CHECK(++once == 1);
    REQUIRE(once == 1);
}
CX_TEST("short-names", "failure abort and skip aliases retain caller events") {
    using namespace cx::test;
    Registry local;
    int evaluated = 0;
    bool continued = false, fatal_continued = false, skip_continued = false;
    unsigned check_line=0, require_line=0, skip_line=0;
    auto failure_body = [&](Context&) {
        check_line = __LINE__ + 1;
        CHECK(++evaluated == 3);
        continued = true;
        require_line = __LINE__ + 1;
        REQUIRE(++evaluated == 3);
        fatal_continued = true;
    };
    auto skip_body = [&](Context&) {
        skip_line = __LINE__ + 1;
        SKIP("explicit opt-in skip");
        skip_continued = true;
    };
    CX_REQUIRE(local.add_function("aliases", "failure", failure_body));
    CX_REQUIRE(local.add_function("aliases", "skip", skip_body));
    const auto result = run(local);
    CX_REQUIRE(result.tests.size() == 2);
    CX_CHECK(result.failed == 1 && result.skipped == 1 && result.exit_code() == 1);
    CX_CHECK(evaluated == 2 && continued && !fatal_continued && !skip_continued);
    const auto& failure = result.tests[0];
    CX_REQUIRE(failure.events.size() == 2);
    CX_CHECK(failure.events[0].source.line == check_line && !failure.events[0].fatal);
    CX_CHECK(failure.events[1].source.line == require_line && failure.events[1].fatal);
    CX_CHECK(failure.events[0].expression == "++evaluated == 3");
    CX_CHECK(failure.events[1].expression == "++evaluated == 3");
    const auto& skip = result.tests[1];
    CX_REQUIRE(skip.events.size() == 1);
    CX_CHECK(skip.events[0].kind == EventKind::skip && skip.events[0].source.line == skip_line);
    CX_CHECK(skip.events[0].message == "explicit opt-in skip");
}

int main() {
    const auto result = cx::test::run();
    for (const auto& test : result.tests)
        for (const auto& event : test.events)
            if (!event.passed)
                std::cerr << test.info.name << ": " << event.expression << " " << event.message << '\n';
    return result.passed == 0 ? 1 : result.exit_code();
}
