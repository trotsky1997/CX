// SPDX-License-Identifier: Apache-2.0
#include <iterator>
int main(){int a[2]={1,2};int* p=a;std::advance(p,1u);return *p;}
