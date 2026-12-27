// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
using Matrix=int[2][3];
static_assert(std::is_same<std::decay_t<Matrix&>,int*>::value);
int main(){return 0;}
