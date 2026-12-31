// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
static_assert(std::is_scalar_v<int&>);
int main(){return 0;}
