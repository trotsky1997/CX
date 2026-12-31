// SPDX-License-Identifier: Apache-2.0
#include <type_traits>
int main(int n,char**){int a[4]={1,2,3,4};std::decay_t<decltype((a))> p=a;return p[n];}
