// SPDX-License-Identifier: Apache-2.0
#include <iterator>
#include <vector>
int main(int n,char**){std::vector<int> values;auto out=std::back_inserter(values);*out++=n;return values[0];}
