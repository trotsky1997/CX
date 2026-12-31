// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
int main(){std::vector<int> v;auto p=std::prev(std::back_inserter(v),0);return 0;}
