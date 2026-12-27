// SPDX-License-Identifier: Apache-2.0
#include <expected>
#include "dispatch_error.hpp"
using cxrt::DispatchError;
using cxrt::DispatchFailure;
using U=std::uint64_t;
using V=cx::rt::native_expected_detail::value_tag;
using E=cx::rt::native_expected_detail::error_tag;
using Storage=cx::rt::native_expected_detail::storage<U,DispatchError>;
using SameStorage=cx::rt::native_expected_detail::storage<unsigned,unsigned>;
using Result=std::expected<U,DispatchError>;
using SameResult=std::expected<unsigned,unsigned>;
constexpr U top=18446744073709551615ull;
constexpr V value_selector=V::select;
constexpr E error_selector=E::select;
static_assert(__is_enum(V)&&__is_enum(E)&&!__is_same(V,E));
static_assert(__is_same(__underlying_type(V),unsigned char));
static_assert(__is_same(__underlying_type(E),unsigned char));
static_assert(sizeof(V)==1&&alignof(V)==1&&sizeof(E)==1&&alignof(E)==1);
static_assert(static_cast<unsigned char>(value_selector)==0&&static_cast<unsigned char>(error_selector)==0);
static_assert(noexcept(Storage(V::select)));
static_assert(noexcept(Storage(V::select,top)));
static_assert(noexcept(Storage(E::select,DispatchError{DispatchFailure::callback_failed,top})));
static_assert(noexcept(SameStorage(V::select,7u))&&noexcept(SameStorage(E::select,8u)));
static_assert(noexcept(Result())&&noexcept(Result(top)));
static_assert(noexcept(Result(std::unexpected(DispatchError{DispatchFailure::invalid_action,top}))));

// Physical layout observation: compiler's actual constexpr sizeof/alignof
// bytes, not an inferred expected representation or assumed tag ABI.
extern "C" const unsigned long cxrt_expected_tag_layout[12]={
    sizeof(V),alignof(V),sizeof(E),alignof(E),
    sizeof(Storage),alignof(Storage),sizeof(SameStorage),alignof(SameStorage),
    sizeof(Result),alignof(Result),sizeof(SameResult),alignof(SameResult)
};

int main(){
    // The actual changed internal constructor overloads. Access only
    // the alternative selected by this constructor.
    Storage zero(V::select);
    Storage full(V::select,top);
    Storage error(E::select,DispatchError{DispatchFailure::callback_failed,top-1});
    if(zero.value!=0||full.value!=top||
       error.error.kind!=DispatchFailure::callback_failed||error.error.index!=top-1)return 1;
    SameStorage same_value(V::select,7u);
    SameStorage same_error(E::select,8u);
    if(same_value.value!=7u||same_error.error!=8u)return 2;

    // All three actual public constructor callers; same T/E remains
    // distinct and uses the appropriate real internal constructor.
    Result result_zero;
    Result result_full(top);
    Result result_error(std::unexpected(DispatchError{DispatchFailure::invalid_action,top}));
    if(!result_zero||*result_zero!=0||!result_full||*result_full!=top||
       result_error||result_error.error().kind!=DispatchFailure::invalid_action||
       result_error.error().index!=top)return 3;
    SameResult ordinary_zero;
    SameResult ordinary_value(17u);
    SameResult ordinary_error(std::unexpected(29u));
    if(!ordinary_zero||*ordinary_zero!=0u||!ordinary_value||*ordinary_value!=17u||
       ordinary_error||ordinary_error.error()!=29u)return 4;
    return 42;
}
