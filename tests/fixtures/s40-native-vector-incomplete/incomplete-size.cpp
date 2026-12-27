// SPDX-License-Identifier: Apache-2.0
#include <vector>
struct Incomplete;
int use(const std::vector<Incomplete>& owner){return static_cast<int>(owner.size());}
int main(){return 0;}
