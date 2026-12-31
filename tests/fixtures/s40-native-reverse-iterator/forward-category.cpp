// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <forward_list>
int main(){using I=std::forward_list<int>::iterator;std::reverse_iterator<I> invalid;return 0;}
