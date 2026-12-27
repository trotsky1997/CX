// SPDX-License-Identifier: Apache-2.0
#include <cx/native_expected_alternative.hpp>
struct Nontrivial {~Nontrivial(){}};
static_assert(!__is_trivially_copyable(Nontrivial));
static_assert(cx::rt::native_expected_detail::alternative<Nontrivial>::valid);
int main(){return 42;}
