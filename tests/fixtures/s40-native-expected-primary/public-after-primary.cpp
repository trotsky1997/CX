// SPDX-License-Identifier: Apache-2.0
#include "cxrt.hpp"
#include <expected>
using U=std::uint64_t;
using Error=cxrt::DispatchError;
using Failure=cxrt::DispatchFailure;
using Result=std::expected<U,Error>;
using Unit=std::expected<void,Error>;
static_assert(__is_same(Result,cxrt::DispatchResult));
static_assert(__is_same(Unit::value_type,void));
static_assert(__is_same(Unit::error_type,Error));
static_assert(!__is_same(Result,Unit));
constexpr U top=18446744073709551615ull;
bool primary_match(const Result&,U) noexcept;
bool primary_error(const Result&,U) noexcept;
extern "C" bool primary_only_checks() noexcept;

int main(){
    if(!primary_only_checks())return 1;
    // Actual nonvoid type crosses this ordinary C++ call boundary.
    Result full(top);
    Result error(std::unexpected(Error{Failure::callback_failed,top-2}));
    if(!primary_match(full,top)||!primary_error(error,top-2))return 2;
    // Completing the real void specialization through the public wrapper
    // after the primary header is essential, not a substitute type.
    Unit empty;
    Unit failure(std::unexpected(Error{Failure::invalid_action,top}));
    if(!empty||failure||failure.error().kind!=Failure::invalid_action||failure.error().index!=top)return 3;
    *empty;
    Unit copied=failure;
    empty=failure;
    if(empty||empty.error().index!=top||copied||copied.error().kind!=Failure::invalid_action)return 4;
    empty=Unit{};
    if(!empty||copied||copied.error().index!=top)return 5;
    *empty;
    empty=copied;
    if(empty||empty.error().index!=top)return 6;
    return 42;
}
