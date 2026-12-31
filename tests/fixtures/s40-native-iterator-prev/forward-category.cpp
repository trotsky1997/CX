// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <forward_list>
int main(){std::forward_list<int> v;auto p=std::prev(v.begin(),0);return 0;}
