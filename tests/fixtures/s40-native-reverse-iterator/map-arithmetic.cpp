// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <map>
int main(){std::map<int,int> m;std::reverse_iterator<decltype(m.end())> r(m.end());r+=1;return 0;}
