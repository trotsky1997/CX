// SPDX-License-Identifier: Apache-2.0
#include "cx/core/error_context.hpp"
#include "cx/core/result.hpp"
#include "cx/test/error_assertions.hpp"
#include "cx/test/unit.hpp"

#include <array>
#include <string_view>

namespace {
using ContextualError = cx::ErrorContext<cx::Error>;
using ContextualResult = cx::Result<int, ContextualError>;

ContextualResult contextual_failure() {
    auto error = cx::Error::overflow(cx::CoreOperation::try_add);
    auto contextual = cx::with_context(error, {cx::ContextKey::stage, 2});
    (void)contextual.push_context({cx::ContextKey::item_index, 7});
    return std::unexpected(contextual);
}
} // namespace

CX_TEST("error assertions", "accepts a matching core error code") {
    cx::Result<int> result = std::unexpected(cx::Error::division_by_zero(cx::CoreOperation::try_div));
    CX_CHECK(cx::test::check_has_error(cx_test_context, result));
    CX_CHECK(cx::test::check_error_code(cx_test_context, result, "cx.core.division_by_zero"));
}

CX_TEST("error assertions", "reports a wrong error code") {
    cx::Result<int> result = std::unexpected(cx::Error::overflow());
    CX_CHECK(!cx::test::error_assertion_detail::result_code(result, "cx.core.out_of_range").matched);
}

CX_TEST("error assertions", "matches structured context frames") {
    const auto result = contextual_failure();
    const std::array expected{
        cx::ContextEntry{cx::ContextKey::stage, 2},
        cx::ContextEntry{cx::ContextKey::item_index, 7},
    };
    CX_CHECK(cx::test::check_error_code(cx_test_context, result, "cx.core.overflow"));
    CX_CHECK(cx::test::check_error_path(cx_test_context, result, expected));
}

CX_TEST("error assertions", "rejects a different or truncated context path") {
    const auto result = contextual_failure();
    const std::array wrong{
        cx::ContextEntry{cx::ContextKey::stage, 2},
        cx::ContextEntry{cx::ContextKey::item_index, 8},
    };
    CX_CHECK(!cx::test::error_assertion_detail::result_path(result, wrong).matched);

    cx::ErrorContext<cx::Error, 1> short_context(cx::Error::overflow());
    (void)short_context.push_context({cx::ContextKey::stage, 2});
    (void)short_context.push_context({cx::ContextKey::item_index, 7});
    const std::array short_path{cx::ContextEntry{cx::ContextKey::stage, 2}};
    CX_CHECK(!cx::test::error_assertion_detail::path_match(short_context, short_path).matched);
}

CX_TEST("error assertions", "matcher reports result state") {
    cx::Result<int> success = 42;
    CX_CHECK(!cx::test::has_error()(success).matched);
    cx::Result<int> failure = std::unexpected(cx::Error::out_of_range());
    CX_CHECK(cx::test::has_error()(failure).matched);
    CX_CHECK(cx::test::error_code_is("cx.core.out_of_range")(failure).matched);
}

CX_TEST("error assertions", "matcher owns expected code and context path") {
    auto code_matcher = [] {
        const std::string expected = "cx.core.overflow";
        return cx::test::error_code_is(expected);
    }();
    auto path_matcher = [] {
        std::array expected{
            cx::ContextEntry{cx::ContextKey::stage, 2},
            cx::ContextEntry{cx::ContextKey::item_index, 7},
        };
        auto matcher = cx::test::error_path_is(expected);
        expected[1] = {cx::ContextKey::item_index, 8};
        return matcher;
    }();
    const auto result = contextual_failure();
    CX_CHECK(code_matcher(result).matched && code_matcher(result.error()).matched);
    CX_CHECK(path_matcher(result).matched && path_matcher(result.error()).matched);
    const auto wrong = cx::Result<int>(42);
    auto missing_code = code_matcher(wrong);
    CX_CHECK(!missing_code.matched);
    CX_CHECK(missing_code.detail == "expected error code \"cx.core.overflow\", got a value");
    auto missing_path = path_matcher(wrong);
    CX_CHECK(!missing_path.matched && missing_path.detail == "expected an error context path, got a value");
}

CX_TEST("error assertions", "failed helper records caller expression and source") {
    using namespace cx::test;
    Registry local;
    CX_REQUIRE(local.add_function("typed", "mismatch", [](Context& context) {
        const auto failure = contextual_failure();
        // Nonfatal error code and fatal context path report distinct assertions.
        const bool matches = check_error_code(context, failure, "cx.core.out_of_range",
            "expected core range", {"caller.cc", "fixture", 12, 4});
        if (matches) context.fail("unexpected code match");
        const std::array expected{
            cx::ContextEntry{cx::ContextKey::stage, 2},
            cx::ContextEntry{cx::ContextKey::item_index, 8},
        };
        require_error_path(context, failure, expected,
            "expected item path", {"caller.cc", "fixture", 18, 6});
        context.fail("unreachable after fatal assertion");
    }));
    const auto result = run(local);
    CX_REQUIRE(result.failed == 1 && result.tests.size() == 1);
    const auto& events = result.tests.front().events;
    CX_REQUIRE(events.size() == 2);
    CX_CHECK(events[0].expression == "expected core range" && !events[0].fatal);
    CX_CHECK(events[0].message == "expected error code \"cx.core.out_of_range\", got \"cx.core.overflow\"");
    CX_CHECK(events[0].source.file == "caller.cc" && events[0].source.line == 12 &&
             events[0].source.column == 4);
    CX_CHECK(events[1].expression == "expected item path" && events[1].fatal);
    CX_CHECK(events[1].message == "error context path differs at frame 1");
    CX_CHECK(events[1].source.file == "caller.cc" && events[1].source.line == 18 &&
             events[1].source.column == 6);
}
