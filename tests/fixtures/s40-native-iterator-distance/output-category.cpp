// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
int main(){std::vector<int> v;auto p=std::back_inserter(v);return std::distance(p,p);}
