// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
static_assert(std::is_scalar_v<int*>);
int main(int n,char**){int a[4]={1,2,3,4};int* p=a;return p[n];}
