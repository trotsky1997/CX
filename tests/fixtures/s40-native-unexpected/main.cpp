// SPDX-License-Identifier: Apache-2.0
#include <cx/native_unexpected.hpp>
#include "dispatch_error.hpp"
using Error=cxrt::DispatchError;
using Failure=cxrt::DispatchFailure;
using U=std::uint64_t;
using Owner=std::unexpected<Error>;
constexpr U top=18446744073709551615ull;
static_assert(__is_same(decltype(std::unexpected(Error{Failure::callback_failed,top})),Owner));
static_assert(__is_same(decltype(cx::rt::declval<const Owner&>().error()),const Error&));
static_assert(__is_same(decltype(cx::rt::declval<Owner&>().error()),Error&));
static_assert(noexcept(std::unexpected(Error{Failure::callback_failed,top})));
static_assert(noexcept(cx::rt::declval<const Owner&>().error()));

// Actual size and alignment bytes of the real class and its real record.
extern "C" const unsigned long cxrt_unexpected_layout[4]={
    sizeof(Owner),alignof(Owner),sizeof(Error),alignof(Error)
};

// The exact bounded future local owner shape, observed ordinary here:
// fully initialized named record, CTAD, const owner, immediate reads.
static bool local_unexpected_shape() noexcept {
    Error input{Failure::callback_failed,18446744073709551557ul};
    const auto result=std::unexpected(input);
    if(result.error().kind!=Failure::callback_failed)return false;
    if(result.error().index!=18446744073709551557ul)return false;
    return true;
}

int main(){
    if(!local_unexpected_shape())return 1;
    Error source{Failure::invalid_action,top};
    const auto first=std::unexpected(source);
    if(first.error().kind!=Failure::invalid_action||first.error().index!=top)return 2;
    // Ordinary independence control: the owner contains its own copy
    // of the initialized fields, not a loan into the original source.
    source.kind=Failure::callback_failed;
    source.index=top-1;
    if(first.error().kind!=Failure::invalid_action||first.error().index!=top)return 3;
    const auto second=std::unexpected(Error{Failure::callback_failed,top-2});
    if(second.error().kind!=Failure::callback_failed||second.error().index!=top-2)return 4;
    if(first.error().kind!=Failure::invalid_action||first.error().index!=top||
       source.kind!=Failure::callback_failed||source.index!=top-1)return 5;
    return 42;
}
