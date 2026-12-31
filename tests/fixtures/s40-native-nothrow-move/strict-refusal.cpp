// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
static_assert(std::is_nothrow_move_constructible<int*>::value);
int main(int n,char**){int a[4]={1,2,3,4};int* p=a;return p[n];}
