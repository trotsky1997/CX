// SPDX-License-Identifier: Apache-2.0
#include <cx/core/bounded.hpp>
#include <cx/core/bounded_number_policy.hpp>
#include <cx/test/runner_main.hpp>
#include <cx/test/unit.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <iostream>
#include <vector>

namespace {

using Score = cx::Bounded<int, 0, 10>;

CX_TEST("numeric", "checked_integer_arithmetic") {
    auto sum = cx::try_add(20, 22);
    CX_REQUIRE(sum);
    CX_CHECK(*sum == 42);

    auto difference = cx::try_sub(9, 14);
    CX_REQUIRE(difference);
    CX_CHECK(*difference == -5);

    auto product = cx::try_mul(-7, 6);
    CX_REQUIRE(product);
    CX_CHECK(*product == -42);

    auto quotient = cx::try_div(-43, 6);
    CX_REQUIRE(quotient);
    CX_CHECK(*quotient == -7);

    auto remainder = cx::try_mod(-43, 6);
    CX_REQUIRE(remainder);
    CX_CHECK(*remainder == -1);

    auto shifted = cx::try_shl(std::uint32_t{3}, 4);
    CX_REQUIRE(shifted);
    CX_CHECK(*shifted == 48u);
    std::cout<<*sum<<","<<*difference<<","<<*product<<","<<*quotient<<","<<*remainder<<","<<*shifted<<";";
}

CX_TEST("numeric", "checked_arithmetic_reports_failures") {
    auto add_overflow = cx::try_add(std::numeric_limits<int>::max(), 1);
    CX_REQUIRE(!add_overflow);
    CX_CHECK(add_overflow.error().kind() == cx::ErrorCode::overflow);
    CX_CHECK(add_overflow.error().operation_id() == cx::CoreOperation::try_add);

    auto subtract_underflow = cx::try_sub(0u, 1u);
    CX_REQUIRE(!subtract_underflow);
    CX_CHECK(subtract_underflow.error().kind() == cx::ErrorCode::overflow);
    CX_CHECK(subtract_underflow.error().operation_id() == cx::CoreOperation::try_sub);

    auto multiply_overflow = cx::try_mul(std::numeric_limits<int>::max(), 2);
    CX_REQUIRE(!multiply_overflow);
    CX_CHECK(multiply_overflow.error().kind() == cx::ErrorCode::overflow);
    CX_CHECK(multiply_overflow.error().operation_id() == cx::CoreOperation::try_mul);

    auto divide_by_zero = cx::try_div(12, 0);
    CX_REQUIRE(!divide_by_zero);
    CX_CHECK(divide_by_zero.error().kind() == cx::ErrorCode::division_by_zero);
    CX_CHECK(divide_by_zero.error().operation_id() == cx::CoreOperation::try_div);

    auto signed_division_overflow =
        cx::try_div(std::numeric_limits<int>::min(), -1);
    CX_REQUIRE(!signed_division_overflow);
    CX_CHECK(signed_division_overflow.error().kind() == cx::ErrorCode::overflow);
    CX_CHECK(signed_division_overflow.error().operation_id() == cx::CoreOperation::try_div);

    auto invalid_shift = cx::try_shl(std::uint32_t{1}, 32);
    CX_REQUIRE(!invalid_shift);
    CX_CHECK(invalid_shift.error().kind() == cx::ErrorCode::invalid_shift);
    CX_CHECK(invalid_shift.error().operation_id() == cx::CoreOperation::try_shl);
    for(const auto& error:{add_overflow.error(),subtract_underflow.error(),multiply_overflow.error(),
                          divide_by_zero.error(),signed_division_overflow.error(),invalid_shift.error()})
        std::cout<<error.operation()<<":"<<error.code()<<";";
}

CX_TEST("numeric", "bounded_construction_and_explicit_policies") {
    auto in_range = Score::make(7);
    CX_REQUIRE(in_range);
    CX_CHECK(in_range->value() == 7);

    auto rejected = Score::make(11);
    CX_REQUIRE(!rejected);
    CX_CHECK(rejected.error().kind() == cx::ErrorCode::out_of_range);
    CX_CHECK(rejected.error().operation_id() == cx::CoreOperation::bounded_make);

    const Score original = *Score::make(8);
    auto preserved = cx::bounded_add(original, 5, cx::BoundedNumberPolicy::preserve_range);
    CX_REQUIRE(preserved);
    CX_CHECK(preserved->value() == original.value());

    auto saturated = cx::bounded_add(original, 5, cx::BoundedNumberPolicy::saturate);
    CX_REQUIRE(saturated);
    CX_CHECK(saturated->value() == Score::upper);

    auto reported = cx::bounded_add(original, 5, cx::BoundedNumberPolicy::report_errors);
    CX_REQUIRE(!reported);
    CX_CHECK(reported.error().kind() == cx::ErrorCode::out_of_range);
    CX_CHECK(reported.error().operation_id() == cx::CoreOperation::bounded_make);

    auto lower_saturated = cx::bounded_sub(original, 20, cx::BoundedNumberPolicy::saturate);
    CX_REQUIRE(lower_saturated);
    CX_CHECK(lower_saturated->value() == Score::lower);

    auto zero_divisor = cx::bounded_div(original, 0, cx::BoundedNumberPolicy::saturate);
    CX_REQUIRE(!zero_divisor);
    CX_CHECK(zero_divisor.error().kind() == cx::ErrorCode::division_by_zero);
    CX_CHECK(zero_divisor.error().operation_id() == cx::CoreOperation::try_div);
    std::cout<<"original:"<<original.value()<<";preserved:"<<preserved->value()<<";upper:"<<saturated->value()
             <<";lower:"<<lower_saturated->value()<<";report:"<<reported.error().code()
             <<";division:"<<zero_divisor.error().code()<<";";
}

CX_TEST("numeric", "dynamic_index_and_slice_preserve_range_errors") {
    std::array<int, 4> values{10, 20, 30, 40};
    auto found = cx::try_at(values, 2);
    CX_REQUIRE(found);
    CX_CHECK(found->get() == 30);

    auto negative_index = cx::try_at(values, -1);
    CX_REQUIRE(!negative_index);
    CX_CHECK(negative_index.error().kind() == cx::ErrorCode::out_of_range);
    CX_CHECK(negative_index.error().operation_id() == cx::CoreOperation::try_at);

    auto end_index = cx::try_at(values, values.size());
    CX_REQUIRE(!end_index);
    CX_CHECK(end_index.error().kind() == cx::ErrorCode::out_of_range);
    CX_CHECK(end_index.error().operation_id() == cx::CoreOperation::try_at);

    auto tail = cx::slice(values, 2, 2);
    CX_REQUIRE(tail);
    CX_CHECK(tail->size() == 2);
    CX_CHECK((*tail)[0] == 30);
    CX_CHECK((*tail)[1] == 40);

    auto empty_tail = cx::slice(values, values.size(), 0);
    CX_REQUIRE(empty_tail);
    CX_CHECK(empty_tail->empty());

    auto invalid_slice = cx::slice(values, 3, 2);
    CX_REQUIRE(!invalid_slice);
    CX_CHECK(invalid_slice.error().kind() == cx::ErrorCode::out_of_range);
    CX_CHECK(invalid_slice.error().operation_id() == cx::CoreOperation::slice);

    auto invalid_offset = cx::slice(values, values.size() + 1, 0);
    CX_REQUIRE(!invalid_offset);
    CX_CHECK(invalid_offset.error().kind() == cx::ErrorCode::out_of_range);
    CX_CHECK(invalid_offset.error().operation_id() == cx::CoreOperation::slice);

    std::vector<int> short_range{1, 2};
    auto stale_bounded_index = cx::try_at(short_range, *Score::make(3));
    CX_REQUIRE(!stale_bounded_index);
    CX_CHECK(stale_bounded_index.error().kind() == cx::ErrorCode::out_of_range);
    CX_CHECK(stale_bounded_index.error().operation_id() == cx::CoreOperation::try_at);
    std::cout<<"found:"<<found->get()<<";tail:"<<(*tail)[0]<<","<<(*tail)[1]
             <<";empty:"<<empty_tail->size()<<";errors:";
    for(const auto& error:{negative_index.error(),end_index.error(),invalid_slice.error(),
                          invalid_offset.error(),stale_bounded_index.error()})
        std::cout<<error.operation()<<":"<<error.code()<<";";
}

} // namespace

int main(int argc, char **argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
