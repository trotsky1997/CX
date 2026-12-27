// SPDX-License-Identifier: Apache-2.0
#include <vector>
struct Incomplete;
auto use(const std::vector<Incomplete>& owner){return owner.get_allocator();}
int main(){return 0;}
