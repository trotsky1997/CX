// SPDX-License-Identifier: Apache-2.0
#include "cx/test/matchers.hpp"

#include <array>
#include <limits>
#include <stdexcept>
#include <iterator>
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

CX_TEST("matchers", "contains accepts a distinct sentinel and traverses once") {
    struct CountedRange {
        const int* values;
        std::ptrdiff_t count;
        mutable unsigned begins = 0;
        auto begin() const {
            ++begins;
            return std::counted_iterator(values, count);
        }
        auto end() const { return std::default_sentinel; }
    };
    const std::array data{3, 5, 8};
    CountedRange present{data.data(), 3};
    CX_CHECK(cx::test::contains(5)(present).matched);
    CX_CHECK(present.begins == 1);
    CountedRange absent{data.data(), 3};
    const auto missing = cx::test::contains(9)(absent);
    CX_CHECK(!missing.matched);
    CX_CHECK(missing.detail == "range range(size=3) does not contain 9");
    CX_CHECK(absent.begins == 1); // Diagnostics don't restart the range.
    CountedRange empty{data.data(), 0};
    const auto empty_result = cx::test::contains(9)(empty);
    CX_CHECK(!empty_result.matched);
    CX_CHECK(empty_result.detail == "range range(size=0) does not contain 9");
    CX_CHECK(empty.begins == 1);
}

CX_TEST("matchers", "owned expected range retains first extra and mismatch diagnostics") {
    auto matcher = [] {
        std::vector<int> local{2, 4};
        auto result = cx::test::range_equal(local);
        local[1] = 9;
        return result;
    }();
    CX_CHECK(matcher(std::vector<int>{2, 4}).matched);
    const auto extra = matcher(std::vector<int>{2, 4, 6});
    CX_CHECK(!extra.matched);
    CX_CHECK(extra.detail == "actual range has more elements; first extra index 2");
    const auto difference = matcher(std::vector<int>{2, 9});
    CX_CHECK(!difference.matched);
    CX_CHECK(difference.detail == "ranges differ at index 1: expected 4, got 9");
}


CX_TEST("matchers", "strict order and typed exceptions retain their outcomes") {
    using namespace cx::test;
    int count=0;
    CX_CHECK(less_than(5)(4).matched);
    CX_CHECK(less_than(5)(5).detail=="expected less than 5, got 5");
    CX_CHECK(throws_as<std::runtime_error>()([&]{++count;throw std::runtime_error("expected");}).matched);
    CX_CHECK(throws_as<std::runtime_error>()([&]{++count;}).detail=="callable returned without throwing");
    CX_CHECK(throws_as<std::runtime_error>()([&]{++count;throw 3;}).detail=="callable threw a different exception type");
    CX_CHECK(count==3);
    bool abort=false,skip=false;
    try { (void)throws_as<std::runtime_error>()([]{throw detail::AbortTest{};}); }
    catch(const detail::AbortTest&) {abort=true;}
    try { (void)throws_as<std::runtime_error>()([]{throw detail::SkipTest{};}); }
    catch(const detail::SkipTest&) {skip=true;}
    CX_CHECK(abort && skip);
}
