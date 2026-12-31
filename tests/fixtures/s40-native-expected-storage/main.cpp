// SPDX-License-Identifier: Apache-2.0
#include <expected>
#include "dispatch_error.hpp"
using cxrt::DispatchError;
using cxrt::DispatchFailure;
using U=std::uint64_t;
using Storage=cx::rt::native_expected_detail::storage<U,DispatchError>;
using SameStorage=cx::rt::native_expected_detail::storage<unsigned,unsigned>;
using VoidStorage=cx::rt::native_expected_detail::void_storage<DispatchError>;
using Result=std::expected<U,DispatchError>;
using SameResult=std::expected<unsigned,unsigned>;
using Unit=std::expected<void,DispatchError>;
constexpr U top=18446744073709551615ull;
struct NonDefaultError {
    unsigned value;
    NonDefaultError()=delete;
    constexpr explicit NonDefaultError(unsigned input) noexcept:value(input){}
};
using NonDefaultResult=std::expected<unsigned,NonDefaultError>;

static_assert(__is_trivially_copyable(Storage)&&__is_trivially_copyable(SameStorage));
static_assert(__is_trivially_copyable(VoidStorage));
static_assert(noexcept(Result())&&noexcept(Result(top)));
static_assert(noexcept(Result(std::unexpected(DispatchError{DispatchFailure::invalid_action,top}))));
static_assert(noexcept(Unit()));
static_assert(noexcept(NonDefaultResult()));

// Actual mixed and same-type and void storage/public result layouts.
// Physical bytes will be read from the compiler-emitted ELF symbol.
extern "C" const unsigned long cxrt_expected_aggregate_layout[12]={
    sizeof(Storage),alignof(Storage),sizeof(SameStorage),alignof(SameStorage),
    sizeof(VoidStorage),alignof(VoidStorage),sizeof(Result),alignof(Result),
    sizeof(SameResult),alignof(SameResult),sizeof(Unit),alignof(Unit)
};

// Lane1's next direct local proof shape is exercised in this ordinary
// workload without an additional compiler action. No inactive reads.
static bool local_mixed_shape() noexcept {
    Storage value{.value=9223372036854775850ul};
    Storage error{.error={DispatchFailure::callback_failed,18446744073709551557ul}};
    if(value.value!=9223372036854775850ul)return false;
    if(error.error.kind!=DispatchFailure::callback_failed)return false;
    if(error.error.index!=18446744073709551557ul)return false;
    return true;
}

int main(){
    if(!local_mixed_shape())return 1;
    Storage zero{.value={}};
    Storage full{.value=top};
    Storage error{.error={DispatchFailure::callback_failed,top-1}};
    if(zero.value!=0||full.value!=top||
       error.error.kind!=DispatchFailure::callback_failed||error.error.index!=top-1)return 2;
    Storage copied=error;
    Storage moved=full;
    moved=error;
    if(moved.error.index!=top-1||copied.error.kind!=DispatchFailure::callback_failed)return 3;
    moved=full;
    if(moved.value!=top||copied.error.index!=top-1)return 4;
    SameStorage same_value{.value=7u};
    SameStorage same_error{.error=8u};
    if(same_value.value!=7u||same_error.error!=8u)return 5;
    same_value=same_error;
    if(same_value.error!=8u)return 6;
    same_value=SameStorage{.value=9u};
    if(same_value.value!=9u||same_error.error!=8u)return 7;
    VoidStorage empty{.empty=0};
    VoidStorage void_error{.error={DispatchFailure::invalid_action,top}};
    if(empty.empty!=0||void_error.error.index!=top)return 8;
    empty=void_error;
    if(empty.error.kind!=DispatchFailure::invalid_action)return 9;
    empty=VoidStorage{.empty=0};
    if(empty.empty!=0||void_error.error.index!=top)return 10;

    Result result_zero;
    Result result_full(top);
    Result result_error(std::unexpected(DispatchError{DispatchFailure::invalid_action,top}));
    if(!result_zero||*result_zero!=0||!result_full||*result_full!=top||
       result_error||result_error.error().kind!=DispatchFailure::invalid_action||
       result_error.error().index!=top)return 11;
    Result result_copy=result_error;
    result_full=result_error;
    if(result_full||result_full.error().index!=top)return 12;
    result_full=Result(top-1);
    if(!result_full||*result_full!=top-1||result_copy||result_copy.error().index!=top)return 13;
    result_full=result_full;
    if(!result_full||*result_full!=top-1)return 14;

    SameResult ordinary_zero;
    SameResult ordinary_value(17u);
    SameResult ordinary_error(std::unexpected(29u));
    if(!ordinary_zero||*ordinary_zero!=0u||!ordinary_value||*ordinary_value!=17u||
       ordinary_error||ordinary_error.error()!=29u)return 15;
    ordinary_value=ordinary_error;
    if(ordinary_value||ordinary_value.error()!=29u)return 16;
    ordinary_value=SameResult(31u);
    if(!ordinary_value||*ordinary_value!=31u||ordinary_error.error()!=29u)return 17;

    Unit unit;
    Unit unit_error(std::unexpected(DispatchError{DispatchFailure::callback_failed,top-2}));
    if(!unit||unit_error||unit_error.error().index!=top-2)return 18;
    *unit;
    Unit unit_copy=unit_error;
    unit=unit_error;
    if(unit||unit.error().kind!=DispatchFailure::callback_failed)return 19;
    unit=Unit{};
    if(!unit||unit_copy||unit_copy.error().index!=top-2)return 20;
    *unit;
    unit=unit_copy;
    if(unit||unit.error().index!=top-2)return 21;

    // Default success must not default-construct E.
    NonDefaultResult no_error;
    NonDefaultResult only_error(std::unexpected(NonDefaultError(37u)));
    if(!no_error||*no_error!=0u||only_error||only_error.error().value!=37u)return 22;
    no_error=only_error;
    if(no_error||no_error.error().value!=37u)return 23;
    no_error=NonDefaultResult(42u);
    if(!no_error||*no_error!=42u||only_error.error().value!=37u)return 24;
    return 42;
}
