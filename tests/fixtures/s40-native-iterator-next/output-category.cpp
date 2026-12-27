// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
int main(){std::vector<int> owner;auto out=std::back_inserter(owner);auto invalid=std::next(out);*invalid=1;return 0;}
