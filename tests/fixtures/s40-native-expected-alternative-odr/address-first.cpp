// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_alternative.hpp>
#include "dispatch_error.hpp"
using Value=cx::rt::native_expected_detail::alternative<std::uint64_t>;
using Error=cx::rt::native_expected_detail::alternative<cxrt::DispatchError>;
using True=cx::rt::is_same<std::uint64_t,std::uint64_t>;
using False=cx::rt::is_reference<cxrt::DispatchError>;

// Reverse actual source declaration order: namespace address/reference
// initializers first, then the corresponding pure value/type demand.
static const bool& value_reference=Value::valid;
static const bool* const error_pointer=&Error::valid;
static const bool& true_reference=True::value;
static const bool* const false_pointer=&False::value;
using ValueCells=int[Value::valid+1];
using ErrorCells=int[Error::valid+1];

extern "C" const bool* first_value_address() noexcept;
extern "C" const bool& first_error_reference() noexcept;
extern "C" const bool* first_true_address() noexcept;
extern "C" const bool& first_false_reference() noexcept;
extern "C" int first_cells() noexcept;

extern "C" const bool& later_value_reference() noexcept{return value_reference;}
extern "C" const bool* later_error_address() noexcept{return error_pointer;}
extern "C" const bool& later_true_reference() noexcept{return true_reference;}
extern "C" const bool* later_false_address() noexcept{return false_pointer;}

int main(){
    // The external TU must return the same canonical object address as
    // the actual second TU, not a copied or fabricated Boolean.
    const bool* v=first_value_address();
    const bool* e=&first_error_reference();
    const bool* t=first_true_address();
    const bool* f=&first_false_reference();
    if(v!=&later_value_reference()||e!=later_error_address()||
       t!=&later_true_reference()||f!=later_false_address())return 1;
    if(&value_reference!=&Value::valid||error_pointer!=&Error::valid||
       &true_reference!=&True::value||false_pointer!=&False::value)return 6;
    if(v==e||v==t||v==f||e==t||e==f||t==f)return 2;
    // Actual external addresses are dereferenced; a literal result alone
    // is insufficient and cannot satisfy the identity checks above.
    if(!*v||!*e||!*t||*f)return 3;
    if(first_cells()!=42)return 4;
    ValueCells a{3,41};
    ErrorCells b{4,42};
    if(a[1]!=41||b[1]!=42)return 5;
    return 42;
}
