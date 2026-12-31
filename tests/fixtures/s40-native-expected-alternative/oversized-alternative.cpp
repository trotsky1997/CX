// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_alternative.hpp>
struct TooLarge {unsigned long a,b,c,d,e,f,g,h,i;};
static_assert(sizeof(TooLarge)>64);
static_assert(__is_trivially_copyable(TooLarge));
static_assert(cx::rt::native_expected_detail::alternative<TooLarge>::valid);
int main(){return 42;}
