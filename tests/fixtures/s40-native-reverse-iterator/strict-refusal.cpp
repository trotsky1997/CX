// SPDX-License-Identifier: Apache-2.0
#include <iterator>
int main(int n,char**){int a[4]={1,2,3,4};std::reverse_iterator<int*> r(a+n);return *r;}
