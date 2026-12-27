// SPDX-License-Identifier: Apache-2.0
#include <iterator>
int main(int n,char**){int a[4]={1,2,3,42};int* p=a;return p[n]+static_cast<int>(std::size(a));}
