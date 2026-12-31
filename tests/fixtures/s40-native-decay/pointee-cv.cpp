// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
static_assert(std::is_same<std::decay_t<const int* const&>,int*>::value);
int main(){return 0;}
