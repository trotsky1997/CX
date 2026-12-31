// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
struct Base { int value; };
struct Derived : Base { int child; };
static_assert(std::is_base_of<Base,Derived>::value);
int main(){Derived d{{19},23};return d.value+d.child;}
