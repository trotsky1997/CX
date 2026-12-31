// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
static_assert(std::is_same<typename std::add_pointer<int(&)[3]>::type,int*>::value);
int main(){return 0;}
