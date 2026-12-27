// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_alternative.hpp>
#include "dispatch_error.hpp"
using Value=cx::rt::native_expected_detail::alternative<std::uint64_t>;
using Error=cx::rt::native_expected_detail::alternative<cxrt::DispatchError>;
using True=cx::rt::is_same<std::uint64_t,std::uint64_t>;
using False=cx::rt::is_reference<cxrt::DispatchError>;

// The actual value-only type demand is written before any address demand.
using ValueCells=int[Value::valid+1];
using ErrorCells=int[Error::valid+1];
// Each namespace initializer creates an actual ODR use before the getters.
static const bool* const value_pointer=&Value::valid;
static const bool& error_reference=Error::valid;
static const bool* const true_pointer=&True::value;
static const bool& false_reference=False::value;

extern "C" const bool* first_value_address() noexcept{return value_pointer;}
extern "C" const bool& first_error_reference() noexcept{return error_reference;}
extern "C" const bool* first_true_address() noexcept{return true_pointer;}
extern "C" const bool& first_false_reference() noexcept{return false_reference;}
extern "C" int first_cells() noexcept {
    if(value_pointer!=&Value::valid||&error_reference!=&Error::valid||
       true_pointer!=&True::value||&false_reference!=&False::value)return 6;
    ValueCells a{1,40};
    ErrorCells b{2,42};
    if(a[1]!=40)return 1;
    return b[1];
}
