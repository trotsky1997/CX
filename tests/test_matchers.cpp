// SPDX-License-Identifier: Apache-2.0
#include "cx/test/matchers.hpp"

#include <array>
#include <limits>
#include <memory>
#include <string>
#include <vector>

CX_TEST("matchers", "equality records success and detailed failure") {
    using cx::test::check_that;
    using cx::test::equal_to;

    CX_CHECK(check_that(cx_test_context, 42, equal_to(42), "42 equals 42"));
    const auto before = cx_test_context.info().source;
    (void)before;
    const auto mismatch = equal_to(42)(41);
    CX_CHECK(!mismatch.matched);
    CX_CHECK(!mismatch.detail.empty());
}

CX_TEST("matchers", "near supports numeric values and rejects invalid tolerance") {
    using cx::test::check_that;
    using cx::test::near;

    CX_CHECK(check_that(cx_test_context, 1.01, near(1.0, 0.02), "value is near"));
    const auto outside = near(1.0, 0.02)(1.1);
    const auto invalid_tolerance = near(1.0, -0.1)(1.0);
    CX_CHECK(!outside.matched);
    CX_CHECK(!outside.detail.empty());
    CX_CHECK(!invalid_tolerance.matched);
    CX_CHECK(!invalid_tolerance.detail.empty());
}

CX_TEST("matchers", "near_relative accepts exact matches and large scale differences") {
    using cx::test::near_relative;

    CX_CHECK(near_relative(42, 0, 0)(42).matched);
    CX_CHECK(near_relative(1.0e9, 0.0, 0.001)(1.0005e9).matched);
    CX_CHECK(near_relative(0.0, 0.01, 0.0)(0.005).matched);
    CX_CHECK(near_relative(100.0, 0.0, 0.1)(111.0).matched);
}

CX_TEST("matchers", "near_relative reports differences outside tolerance") {
    using cx::test::near_relative;

    const auto result = near_relative(100.0, 0.1, 0.01)(102.0);
    CX_CHECK(!result.matched);
    CX_CHECK(!result.detail.empty());
}

CX_TEST("matchers", "near_relative rejects negative tolerances") {
    using cx::test::near_relative;

    const auto absolute = near_relative(1.0, -0.1, 0.0)(1.0);
    const auto relative = near_relative(1.0, 0.0, -0.1)(1.0);
    CX_CHECK(!absolute.matched);
    CX_CHECK(!absolute.detail.empty());
    CX_CHECK(!relative.matched);
    CX_CHECK(!relative.detail.empty());
}

CX_TEST("matchers", "near_relative rejects NaN values and tolerances") {
    using cx::test::near_relative;
    const double nan = std::numeric_limits<double>::quiet_NaN();

    const auto actual = near_relative(1.0, 0.0, 0.0)(nan);
    CX_CHECK(!actual.matched);
    CX_CHECK(!actual.detail.empty());
    CX_CHECK(!near_relative(nan, 0.0, 0.0)(1.0).matched);
    CX_CHECK(!near_relative(1.0, nan, 0.0)(1.0).matched);
    CX_CHECK(!near_relative(1.0, 0.0, nan)(1.0).matched);
}

CX_TEST("matchers", "near_relative rejects infinite values and tolerances") {
    using cx::test::near_relative;
    const double infinity = std::numeric_limits<double>::infinity();

    const auto actual = near_relative(1.0, 0.0, 0.0)(infinity);
    CX_CHECK(!actual.matched);
    CX_CHECK(!actual.detail.empty());
    CX_CHECK(!near_relative(infinity, 0.0, 0.0)(infinity).matched);
    CX_CHECK(!near_relative(1.0, infinity, 0.0)(1.0).matched);
    CX_CHECK(!near_relative(1.0, 0.0, infinity)(1.0).matched);
}

CX_TEST("matchers", "contains supports strings and ranges") {
    using cx::test::check_that;
    using cx::test::contains;

    const std::string word = "toolchain";
    const std::vector<int> values{3, 5, 8};
    CX_CHECK(check_that(cx_test_context, word, contains('c'), "string contains character"));
    CX_CHECK(check_that(cx_test_context, values, contains(5), "range contains value"));
    const auto absent = contains(7)(values);
    CX_CHECK(!absent.matched);
    CX_CHECK(!absent.detail.empty());
}

CX_TEST("matchers", "range comparison reports first difference and length mismatch") {
    using cx::test::check_that;
    using cx::test::range_equal;

    const std::array<int, 3> expected{2, 4, 6};
    const std::vector<int> same{2, 4, 6};
    const std::vector<int> different{2, 9, 6};
    const std::array<int, 2> short_range{2, 4};
    CX_CHECK(check_that(cx_test_context, same, range_equal(expected), "equal ranges"));
    const auto mismatch = range_equal(expected)(different);
    const auto short_result = range_equal(expected)(short_range);
    CX_CHECK(!mismatch.matched);
    CX_CHECK(mismatch.detail.find("index 1") != std::string::npos);
    CX_CHECK(!short_result.matched);
    CX_CHECK(short_result.detail.find("index 2") != std::string::npos);
}

CX_TEST("matchers", "move-only expected values remain owned by callable") {
    using cx::test::check_that;
    auto expected = std::make_unique<int>(17);
    auto matcher = [value = std::move(expected)](int actual) {
        return cx::test::MatchResult{actual == *value, actual == *value ? std::string{} : "integer differed"};
    };
    auto moved_matcher = std::move(matcher);
    CX_CHECK(check_that(cx_test_context, 17, std::move(moved_matcher), "move-only matcher"));
}
