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
