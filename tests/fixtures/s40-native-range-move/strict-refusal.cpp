// SPDX-License-Identifier: Apache-2.0
#include <algorithm>
int main(int n,char**){int a[4]={1,2,3,4},b[4]={};auto* end=std::move(a,a+4,b);return end[-n];}
