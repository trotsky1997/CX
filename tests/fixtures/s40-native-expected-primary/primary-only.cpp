// SPDX-License-Identifier: Apache-2.0
#include "cxrt.hpp"
using Result=cxrt::DispatchResult;
using U=std::uint64_t;
using Error=cxrt::DispatchError;
using Failure=cxrt::DispatchFailure;
static_assert(__is_same(Result,std::expected<U,Error>));
static_assert(__is_same(Result::value_type,U));
static_assert(__is_same(Result::error_type,Error));
constexpr U top=18446744073709551615ull;

// This actual ordinary C++ reference boundary must resolve to the same
// standard specialization in the public-wrapper consumer.
bool primary_match(const Result& current,U expected) noexcept {
    return current && *current==expected;
}
bool primary_error(const Result& current,U expected) noexcept {
    return !current && current.error().kind==Failure::callback_failed && current.error().index==expected;
}
extern "C" bool primary_only_checks() noexcept {
    Result zero;
    Result full(top);
    Result failure(std::unexpected(Error{Failure::callback_failed,top-1}));
    return primary_match(zero,0)&&primary_match(full,top)&&primary_error(failure,top-1);
}
