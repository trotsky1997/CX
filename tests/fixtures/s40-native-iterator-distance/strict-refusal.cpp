// SPDX-License-Identifier: Apache-2.0
#include <iterator>
int main(int n,char**){int a[4]={1,2,3,4};return static_cast<int>(std::distance(a+0,a+n));}
